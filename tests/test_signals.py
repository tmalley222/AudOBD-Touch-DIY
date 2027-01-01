"""The signal DB and the request framing.

The framing tests are the important ones. An exact CAN frame count is what
removes the CX's ATST hold, and getting it wrong is silent: the adapter returns
the length header plus frame 0 and stops. Every expected value below is a
request that was verified complete on the car.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))

import signals as S  # noqa: E402


class TestDatabase(unittest.TestCase):
    def setUp(self):
        self.sigs = S.load()

    def test_loads_and_validates(self):
        self.assertTrue(self.sigs)
        self.assertEqual(S.validate(self.sigs), [])

    def test_every_signal_has_a_preferred_method(self):
        for sig in self.sigs.values():
            self.assertIsNotNone(sig.method, sig.name)

    def test_gauge_rule_needs_a_proven_decode_and_a_name(self):
        for sig in self.sigs.values():
            if sig.gauge_ok:
                self.assertEqual(sig.decode_status, "CONFIRMED", sig.name)
                self.assertIn(sig.identity_status, ("CONFIRMED", "LIKELY"), sig.name)
                self.assertEqual(sig.likely, sig.identity_status == "LIKELY", sig.name)
                self.assertTrue(sig.supported, sig.name)
            else:
                self.assertTrue(sig.blocked_because, sig.name)

    def test_blocked_signals_show_their_raw_identifier(self):
        """A candidate called OIL is how this project shipped a reading 20 F
        off the car's own dash. Blocked signals name the PID/DID instead."""
        for sig in self.sigs.values():
            if not sig.gauge_ok:
                self.assertEqual(sig.display_name, sig.method.key, sig.name)

    def test_known_wrong_labels_stay_off_the_gauge(self):
        # A missing standard PID 5C does not exclude the independently read
        # UDS oil channels; 209C is drag torque and must never be oil pressure.
        self.assertTrue(self.sigs["oil_temp"].gauge_ok)
        self.assertTrue(self.sigs["oil_temp_calculated"].gauge_ok)
        self.assertEqual(self.sigs["oil_pressure_uds"].unit, "Nm")
        self.assertEqual(self.sigs["oil_pressure_uds"].label, "Engine drag torque")
        self.assertEqual(self.sigs["did_2055"].unit, "%")
        # The car is catless, so the ECU's modelled catalyst temperature
        # describes nothing physical.
        for name in ("catalyst_temp_b1s1", "catalyst_temp_b2s1"):
            self.assertFalse(self.sigs[name].gauge_ok, name)
        # PID 70 commanded boost is unsupported and wasted a slot for a drive.
        self.assertFalse(self.sigs["boost_commanded_a"].supported)
        self.assertFalse(self.sigs["boost_commanded_a"].gauge_ok)

    def test_293b_is_rail_target_not_boost_target(self):
        sig = self.sigs["rail_pressure_target"]
        self.assertTrue(sig.gauge_ok)
        self.assertEqual(sig.unit, "kPa")
        self.assertIn("rail", sig.label.lower())
        self.assertNotIn("boost", sig.label.lower())

    def test_map_uds_is_the_absolute_pressure(self):
        """202A and PID 70 agree to 0.10 kPa. PID 70 is shown as boost, this
        one as pressure from zero."""
        self.assertEqual(self.sigs["map_uds"].unit, "kPa")
        self.assertAlmostEqual(self.sigs["map_uds"].method.decode_value(bytes.fromhex("03F2")), 101.0)
        self.assertIn("absolute", self.sigs["map_uds"].label)

    def test_only_the_chosen_likely_readings(self):
        likely = {s.name for s in self.sigs.values() if s.likely}
        self.assertEqual(likely, {"did_39c1", "did_2981", "did_2982", "did_2025", "did_2932", "did_296f", "did_468d",
                                  *(f"timing_retard_cyl{i}" for i in range(1, 7)), *(f"misfire_cyl{i}" for i in range(1, 7))})

    def test_a_copy_names_a_reading_that_can_be_shown(self):
        shown = {s.method.id for s in self.sigs.values() if s.gauge_ok} | {"obd01_3C", "obd01_3D"}   # the ECU catalyst temperatures: both copies blocked
        for sig in self.sigs.values():
            if sig.redundant_with:
                self.assertFalse(sig.gauge_ok, sig.name)
                if sig.identity_status == "CONFIRMED":
                    self.assertIn(sig.redundant_with, shown, sig.name)

    def test_replies_that_are_not_values(self):
        for name in ("did_29d1", "did_4190"):
            sig = self.sigs[name]
            self.assertGreater(sig.method.decode_value(bytes.fromhex("7FFF")), sig.range[1])
        self.assertIn("60736", self.sigs["did_5122"].method.valid_if)

    def test_joined_injection_count(self):
        names = list(self.sigs)
        self.assertEqual(names[-1], "di_count")
        self.assertEqual(len(names), 206)
        self.assertEqual(self.sigs["di_count"].method.decode_value(bytes.fromhex("0060726D")), 6320749)


class TestDecode(unittest.TestCase):
    def setUp(self):
        self.sigs = S.load()

    def test_engine_speed(self):
        # J1979: (A*256+B)/4. 0x0B 0xB8 = 3000 -> 750 rpm.
        self.assertAlmostEqual(
            self.sigs["engine_speed"].method.decode_value(bytes([0x0B, 0xB8])), 750.0)

    def test_coolant_temp(self):
        # A-40. 0x7B = 123 -> 83 C.
        self.assertAlmostEqual(
            self.sigs["coolant_temp"].method.decode_value(bytes([0x7B])), 83.0)

    def test_ignition_timing_can_go_negative(self):
        # A/2-64. 0x80 = 128 -> 0 deg; 0x00 -> -64.
        m = self.sigs["ignition_timing"].method
        self.assertAlmostEqual(m.decode_value(bytes([0x80])), 0.0)
        self.assertAlmostEqual(m.decode_value(bytes([0x00])), -64.0)

    def test_lambda_ceiling_is_numeric_saturation(self):
        """Numeric saturation alone does not establish fuel cut or its cause."""
        value = self.sigs["lambda_b1s1"].method.decode_value(
            bytes([0xFF, 0xFF, 0x00, 0x00]))
        self.assertAlmostEqual(value, 2.0, places=4)

    def test_offset_reads_the_right_bytes(self):
        """PID 34 carries lambda in A-B and sensor current in C-D."""
        data = bytes([0x80, 0x00, 0x80, 0x00])
        self.assertAlmostEqual(
            self.sigs["lambda_b1s1"].method.decode_value(data), 1.0, places=4)
        self.assertAlmostEqual(
            self.sigs["o2_b1s1_current"].method.decode_value(data), 0.0, places=4)

    def test_valid_if_reads_the_support_bit(self):
        """PID 70's support byte gates each sub-value. Commanded boost is bit 0
        and is clear on this ECU; actual boost is bit 1 and is set."""
        cmd = self.sigs["boost_commanded_a"].method
        act = self.sigs["boost_actual_a"].method
        supported_actual_only = bytes([0x02] + [0] * 9)
        self.assertFalse(cmd.is_valid(supported_actual_only))
        self.assertTrue(act.is_valid(supported_actual_only))

    def test_decode_expressions_reject_anything_unsafe(self):
        for bad in ("__import__('os').system('x')", "open('f')", "A.__class__",
                    "[A,B]", "lambda: 1", "A if B else C"):
            with self.assertRaises(S.DecodeError, msg=bad):
                S.compile_expr(bad)

    def test_independent_oil_and_atf_references(self):
        self.assertAlmostEqual(self.sigs["oil_temp"].method.decode_value(bytes.fromhex("0F1F")), 113.95)
        self.assertEqual(self.sigs["oil_temp_calculated"].method.decode_value(bytes.fromhex("0474")), 114)
        self.assertEqual(self.sigs["atf_temp"].method.decode_value(bytes.fromhex("83")), 91)

    def test_corrected_legacy_209c_and_2055_references(self):
        # Their signal keys are kept for saved ID compatibility. 2055 is a copy
        # of fan 1; 209C is shown as drag torque.
        self.assertEqual(self.sigs["oil_pressure_uds"].method.decode_value(bytes.fromhex("00C4")), 19.6)
        self.assertEqual(self.sigs["did_2055"].method.decode_value(bytes.fromhex("1006")), 41.02)
        self.assertTrue(self.sigs["oil_pressure_uds"].gauge_ok)
        self.assertFalse(self.sigs["did_2055"].gauge_ok)
        self.assertTrue(self.sigs["fan_1_activation"].gauge_ok)
        self.assertEqual(self.sigs["fan_1_activation"].method.decode_value(bytes.fromhex("1006")), 41.02)
        self.assertEqual(S.reply_payload_bytes([self.sigs[n].method for n in
            ("did_2055", "fan_1_activation")]), 5)
        alias_batches = S.batch_names(["did_2055", "timing_retard_cyl1",
                                      "timing_retard_cyl2", "fan_1_activation"], self.sigs)
        self.assertTrue(any("did_2055" in b and "fan_1_activation" in b
                            for b in alias_batches))
        self.assertTrue(self.sigs["fan_2_activation"].gauge_ok)
        self.assertEqual(self.sigs["fan_2_activation"].method.decode_value(bytes.fromhex("0CF8")), 33.20)
        self.assertTrue(self.sigs["battery_voltage_uds"].gauge_ok)
        self.assertEqual(self.sigs["battery_voltage_uds"].method.decode_value(bytes.fromhex("36C0")), 14.016)

    def test_bank_two_charge_air_presence(self):
        m = self.sigs["charge_air_temp_b2s1"].method
        self.assertTrue(m.is_valid(bytes.fromhex("055F006000")))
        self.assertEqual(m.decode_value(bytes.fromhex("055F006000")), 56)
        self.assertFalse(m.is_valid(bytes.fromhex("015F000000")))

    def test_pid38_is_bank_two_sensor_one(self):
        """PID13=33 resolves the old PID38 ambiguity; C-D carry pump current."""
        data = bytes.fromhex("80008000")
        self.assertTrue(self.sigs["lambda_b2s1"].gauge_ok)
        self.assertTrue(self.sigs["o2_b2s1_current"].gauge_ok)
        self.assertEqual(self.sigs["lambda_b2s1"].method.key, "38")
        self.assertEqual(self.sigs["lambda_b2s1"].method.decode_value(data), 1)
        self.assertEqual(self.sigs["o2_b2s1_current"].method.decode_value(data), 0)
        self.assertEqual(S.reply_payload_bytes([self.sigs[n].method for n in
            ("lambda_b2s1", "o2_b2s1_current")]), 6)

    def test_decode_expression_rejects_unknown_names(self):
        tree = S.compile_expr("Z*2")
        with self.assertRaises(S.DecodeError):
            S.eval_expr(tree, bytes([1, 2]))


class TestFraming(unittest.TestCase):
    """Verified complete on the car, 0 ms prompt wait each."""

    def setUp(self):
        self.sigs = S.load()

    def methods(self, *names):
        return [self.sigs[n].method for n in names]

    def test_single_frame_reply(self):
        # 010C1 -- rpm alone. payload = 1 + (1+2) = 4 bytes, one frame.
        m = self.methods("engine_speed")
        self.assertEqual(S.reply_payload_bytes(m), 4)
        self.assertEqual(S.reply_frames(m), 1)
        self.assertEqual(S.request_text(m), "010C1")

    def test_four_pids_is_two_frames(self):
        # 010C1149442 on the car. 0C(2) 11(1) 49(1) 44(2)
        # payload = 1 + 3 + 2 + 2 + 3 = 11 -> 1 + ceil(5/7) = 2 frames.
        m = self.methods("engine_speed", "throttle_position",
                         "pedal_d", "lambda_commanded")
        self.assertEqual(S.reply_payload_bytes(m), 11)
        self.assertEqual(S.reply_frames(m), 2)
        self.assertEqual(S.request_text(m), "010C1149442")

    def test_six_pids_is_three_frames(self):
        # 010C114944340E3 on the car. adds 34(4) and 0E(1)
        # payload = 11 + 5 + 2 = 18 -> 1 + ceil(12/7) = 3 frames.
        m = self.methods("engine_speed", "throttle_position", "pedal_d",
                         "lambda_commanded", "lambda_b1s1", "ignition_timing")
        self.assertEqual(S.reply_payload_bytes(m), 18)
        self.assertEqual(S.reply_frames(m), 3)
        self.assertEqual(S.request_text(m), "010C114944340E3")

    def test_six_dids_is_four_frames(self):
        # STPX H:7E0, D:22F40CF411F405202A293B209C, R:4 on the car.
        # Each DID echoes 2 bytes. widths 2,1,1,2,2,2.
        # payload = 1 + 4+3+3+4+4+4 = 23 -> 1 + ceil(17/7) = 4 frames.
        class Fake(S.Method):
            pass
        widths = {"F40C": 2, "F411": 1, "F405": 1,
                  "202A": 2, "293B": 2, "209C": 2}
        m = [S.Method(id=k, type="uds22", width=w, decode="A", key=k)
             for k, w in widths.items()]
        self.assertEqual(S.reply_payload_bytes(m), 23)
        self.assertEqual(S.reply_frames(m), 4)
        self.assertEqual(
            S.request_text(m),
            "STPX H:7E0, D:22F40CF411F405202A293B209C, R:4")

    def test_r1_would_truncate_a_multiframe_reply(self):
        """The bug that cost this project weeks: R:1 on an 11-byte reply gets
        `00B` plus frame 0 and nothing else, 100% of the time (n=30)."""
        m = self.methods("engine_speed", "throttle_position",
                         "pedal_d", "lambda_commanded")
        self.assertGreater(S.reply_frames(m), 1)

    def test_shared_pid_is_echoed_once(self):
        """Lambda and sensor current both live in PID 34. Asking for both must
        not count the echo or the payload twice."""
        both = self.methods("lambda_b1s1", "o2_b1s1_current")
        one = self.methods("lambda_b1s1")
        self.assertEqual(S.reply_payload_bytes(both), S.reply_payload_bytes(one))

    def test_batches_cannot_mix_modes(self):
        m = self.methods("engine_speed") + self.methods("rail_pressure_target")
        with self.assertRaises(ValueError):
            S.request_text(m)

    def test_module_qualified_collision_and_capture_coverage(self):
        engine = self.sigs["gear_uds"].method
        trans = self.sigs["tcu_did_210f"].method
        self.assertEqual((engine.key, engine.width, engine.tx), ("210F", 2, 0x7E0))
        self.assertEqual((trans.key, trans.width, trans.tx), ("210F", 1, 0x7E1))
        with self.assertRaises(ValueError):
            S.request_text([engine, trans])
        routes = {(s.method.tx, s.method.key) for s in self.sigs.values()
                  if s.capture and s.method.type == "uds22"}
        self.assertGreaterEqual(len([x for x in routes if x[0] == 0x7E0]), 111)
        self.assertGreaterEqual(len([x for x in routes if x[0] == 0x7E1]), 39)

    def test_raw_chunks_preserve_packed_record(self):
        chunks = [self.sigs[f"did_f470_raw_{i}"].method for i in range(1, 6)]
        data = bytes.fromhex("05112233445566778899")
        self.assertEqual([m.decode_value(data) for m in chunks],
                         [0x0511, 0x2233, 0x4455, 0x6677, 0x8899])
        counter = [self.sigs[f"did_4267_raw_{i}"].method for i in (1, 2)]
        self.assertEqual([m.decode_value(bytes.fromhex("FFFF0001")) for m in counter],
                         [65535, 1])

    def test_auto_batches_never_mix_module_or_exceed_uds_dids(self):
        names = [n for n, s in self.sigs.items() if s.capture and s.supported]
        batches = S.batch_names(names, self.sigs)
        self.assertCountEqual([n for b in batches for n in b], names)
        for batch in batches:
            methods = [self.sigs[n].method for n in batch]
            self.assertLessEqual(len(batch), 6)
            self.assertEqual(len({(m.tx, m.rx, m.type) for m in methods}), 1)
            if methods[0].type == "uds22":
                self.assertLessEqual(len({m.key for m in methods}), 3)


if __name__ == "__main__":
    unittest.main(verbosity=2)
