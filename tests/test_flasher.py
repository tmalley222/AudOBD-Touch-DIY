"""The DIY USB flow is always simulated in tests. No device or network required."""
from pathlib import Path
import json
import subprocess
import tempfile
import tomllib
import unittest
from unittest.mock import patch

from tools import flasher
from tools.check import check_public_path

PORT = "/dev/cu.usbserial-123"
BRIDGE = {"vid": "0x1A86", "pid": "0x7523", "serialNumber": "test"}


def report(*ports):
    data = [{"port": {"address": name, "protocol": "serial", "properties": props}}
            for name, props in ports]
    return {"detected_ports": data}


EMPTY = report()
ONE = report((PORT, BRIDGE))


class Toolchain(unittest.TestCase):
    def test_launcher_and_downloads(self):
        check_public_path("tools/flash_mac.sh")
        with self.assertRaises(SystemExit):
            check_public_path("Unexpected.command")
        subprocess.run(["/bin/bash", "-n", flasher.ROOT / "tools/flash_mac.sh"], check=True)
        for path, pins in tomllib.loads(flasher.PINS.read_text()).items():
            self.assertFalse(Path(path).is_absolute() or ".." in Path(path).parts)
            self.assertIn(set(pins), ({"x86_64", "arm64"}, {"both"}))
            for url, digest in pins.values():
                self.assertTrue(url.startswith(("https://github.com/arduino/", "https://github.com/espressif/",
                                                "https://downloads.arduino.cc/")))
                self.assertRegex(digest, "^[0-9a-f]{64}$")

    def test_bad_download_never_extracted(self):
        def corrupt(cmd, **kwargs):
            Path(cmd[cmd.index("-o") + 1]).write_bytes(b"incomplete")

        with tempfile.TemporaryDirectory() as folder, patch.object(subprocess, "run", side_effect=corrupt) as run:
            with self.assertRaisesRegex(SystemExit, "verification"):
                flasher.prepare(Path(folder), "arm64")
            self.assertEqual(run.call_count, 1)
            self.assertFalse(list(Path(folder).rglob(".verified")))

    def test_reuse_and_repair_cache(self):
        def mock_unpack(cmd, **kwargs):
            unpacked = Path(cmd[cmd.index("-C") + 1])
            (unpacked / "arduino-cli").touch()

        with tempfile.TemporaryDirectory() as folder, patch.object(flasher, "PINS") as pins, \
             patch.object(flasher, "download") as fetch, patch.object(subprocess, "run", side_effect=mock_unpack):
            pins.read_bytes.return_value = b'[bin]\nboth=["test","hash"]'
            cache = Path(folder)
            cli, config = flasher.prepare(cache, "arm64")
            self.assertTrue(cli.is_file())
            self.assertTrue(Path(json.loads(config.read_text())["directories"]["user"]).is_relative_to(cache))
            flasher.prepare(cache, "arm64")
            self.assertEqual(fetch.call_count, 1)
            cli.unlink()
            flasher.prepare(cache, "arm64")
            self.assertEqual(fetch.call_count, 2)
            self.assertTrue(cli.is_file())


class Setup(unittest.TestCase):
    def setUp(self):
        self.uploads = []
        self.responses = iter([True, True])
        self.scans = iter([EMPTY, ONE, ONE])
        self.hashes = iter(["same", "same"])

    def execute(self):
        def command(cmd, **kwargs):
            if cmd[1:] == ["board", "list", "--json"]:
                return subprocess.CompletedProcess(cmd, 0, stdout=json.dumps(next(self.scans)))
            self.assertEqual(cmd[1], "upload")
            self.uploads.append(cmd)

        with patch.object(subprocess, "run", side_effect=command), \
             patch.object(flasher, "confirm", side_effect=self.responses), \
             patch.object(flasher, "image_hashes", side_effect=self.hashes):
            flasher.guide(["mock"], {})

    def test_no_write_without_separate_confirmation(self):
        for actions in [[False], [True, False]]:
            self.setUp()
            self.responses = iter(actions)
            self.execute()
            self.assertEqual(self.uploads, [])

    def test_reject_unknown_duplicate_or_unstable_usb(self):
        for invalid in [{}, {"error": "bad", **EMPTY}, report((PORT, {})),
                        report((PORT, BRIDGE), (PORT, BRIDGE)), report(("COM1", BRIDGE)),
                        report((PORT, BRIDGE), (PORT + "1", BRIDGE)), report((PORT, {"vid": "wrong"}))]:
            self.setUp()
            self.scans = iter([EMPTY, invalid])
            with self.assertRaises(ValueError):
                self.execute()
            self.assertEqual(self.uploads, [])

    def test_unplug_or_change_after_approval(self):
        for last in [EMPTY, report((PORT, {**BRIDGE, "serialNumber": "changed"})), ONE]:
            self.setUp()
            self.scans = iter([EMPTY, ONE, last])
            self.hashes = iter(["same", "changed"])
            with self.assertRaisesRegex(ValueError, "changed"):
                self.execute()
            self.assertEqual(self.uploads, [])

    def test_replug_and_retry_use_exact_port_and_build(self):
        self.scans = iter([ONE, EMPTY, EMPTY, ONE, ONE])
        self.responses = iter([True] * 4)
        self.execute()
        self.assertEqual(self.uploads, [["mock", "upload", "--fqbn", "esp32:esp32:esp32:PartitionScheme=custom",
                                        "--port", PORT, "--input-dir", flasher.ROOT / "build/touch",
                                        "firmware/audobd"]])


if __name__ == "__main__":
    unittest.main()
