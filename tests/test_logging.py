"""Offline checks for the gauge catalogue and recording coverage."""
from pathlib import Path
import importlib.util
from collections import defaultdict
import json
import unittest

ROOT = Path(__file__).resolve().parents[1]


class LoggingTests(unittest.TestCase):
    def test_coverage(self):
        spec = importlib.util.spec_from_file_location("audit_logging", ROOT / "tools/audit_logging.py")
        audit = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(audit)
        coverage = audit.Coverage()
        names = ["engine_speed", "pedal_d", "stft_b1", "stft_b2"]
        data = defaultdict(list, {
            0: [(5000, 1500), (6100, 1700), (7160, 950), (8050, 1200)],
            1: [(5200, 65), (6180, 50), (7000, 10), (8090, 75)],
            2: [(5600, 3), (5900, 3), (6500, 2), (8190, 4)],
            3: [(5450, 2), (7000, 3), (8190, 4)],
        })
        coverage.add(names, data, 5000, 3700)
        self.assertEqual((coverage.seconds, coverage.demand, coverage.together["STFT"]), (3, 2, 1))
        self.assertEqual((coverage.counts["stft_b1"], coverage.loaded["stft_b1"]), (3, 2))

    def test_public_catalogue(self):
        data = json.loads((ROOT / "signals/catalogue.json").read_text())
        names = [row["name"] for row in data["signals"]]
        self.assertEqual(len(set(names)), len(names))
        self.assertIn("engine_speed", names)
        for row in data["signals"]:
            self.assertEqual(set(row), {"name", "label", "method", "supported"})
            self.assertEqual(set(row["method"]), {"tx", "type", "key"})


if __name__ == "__main__":
    unittest.main()
