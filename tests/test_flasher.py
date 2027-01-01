"""The DIY USB flow is always simulated in tests. No device or network required."""
from pathlib import Path
import json
import io
import subprocess
import tempfile
import tomllib
import unittest
from unittest.mock import Mock, patch

from tools import flasher
from tools.check import check_public_path

PORT = "COM27" if flasher.WINDOWS else "/dev/cu.usbserial-123"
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
        if not flasher.WINDOWS:
            subprocess.run(["/bin/bash", "-n", flasher.ROOT / "tools/flash_mac.sh"], check=True)
        for path, pins in tomllib.loads((flasher.ROOT / "tools/flasher.toml").read_text()).items():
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
                flasher.prepare(Path(folder), "win64" if flasher.WINDOWS else "arm64")
            self.assertEqual(run.call_count, 1)
            self.assertFalse(list(Path(folder).rglob(".verified")))

    def test_reuse_and_repair_cache(self):
        def mock_unpack(cmd, **kwargs):
            unpacked = Path(cmd[cmd.index("-C") + 1])
            (unpacked / ("arduino-cli" + flasher.EXE)).touch()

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
                        report((PORT, BRIDGE), (PORT, BRIDGE)), report(("COM0", BRIDGE)),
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

    def test_native_window_requires_fresh_approval_for_each_action(self):
        for replies, expected in [("", 0), ("connect abc\n", 0), ("connect abc\nconnect abc\n", 0),
                                  ("connect abc\nreview abc\n", 0), ("connect abc\nreview def\n", 1)]:
            with self.subTest(replies=replies):
                self.setUp()
                events = io.StringIO()
                window = flasher.AppChannel(io.StringIO(replies), events)

                def command(cmd, **kwargs):
                    if cmd[1:] == ["board", "list", "--json"]:
                        return subprocess.CompletedProcess(cmd, 0, stdout=json.dumps(next(self.scans)))
                    self.assertEqual(cmd[1], "upload")
                    self.uploads.append(cmd)

                with patch.object(flasher, "window", window), \
                     patch.object(flasher.secrets, "token_hex", side_effect=["abc", "def"]), \
                     patch.object(flasher, "image_hashes", side_effect=self.hashes), \
                     patch.object(subprocess, "run", side_effect=command):
                    flasher.guide(["mock"], {})
                self.assertEqual(len(self.uploads), expected)
                payloads = [json.loads(s) for s in events.getvalue().splitlines()]
                self.assertEqual(payloads[0], {"stage": "connect", "token": "abc"})
                self.assertNotIn("serialNumber", events.getvalue())
                if replies:
                    self.assertEqual(payloads[1]["port"], PORT)
                    self.assertEqual(payloads[1]["stage"], "review")
                if expected:
                    self.assertEqual([e["stage"] for e in payloads[-2:]], ["upload", "done"])

    def test_only_reviewed_native_files_allowed(self):
        for name in ("Flasher", "Session", "Icon", "Disk"):
            check_public_path("tools/mac/" + name + ".swift")
        for name in ("tools/mac/Unexpected.swift", "tools/mac/anything.app/Contents/MacOS/private.swift"):
            with self.assertRaises(SystemExit):
                check_public_path(name)

    def test_window_does_not_display_raw_error_details(self):
        events = io.StringIO()
        window = flasher.AppChannel(io.StringIO(), events)
        with patch.object(flasher, "window", window):
            for stage in ("check", "package", "scan", "connect"):
                flasher.status(stage)
                flasher.failure(ValueError("verification failed at a private path"))
        self.assertNotIn("private path", events.getvalue())
        self.assertEqual([json.loads(s)["stage"] for s in events.getvalue().splitlines()].count("error"), 4)

    @patch.object(flasher, "WINDOWS", True)
    def test_windows_port_and_confirmation(self):
        device = report(("com27", BRIDGE))
        self.scans = iter([EMPTY, device, device])
        self.responses = iter([True, False])
        self.execute()
        self.assertFalse(self.uploads)
        self.setUp()
        self.scans = iter([EMPTY, device, device])
        self.execute()
        self.assertEqual(len(self.uploads), 1)
        self.assertEqual(self.uploads[0][self.uploads[0].index("--port") + 1], "COM27")

    @patch.object(flasher, "WINDOWS", True)
    def test_windows_refuses_malformed_duplicate_or_swapped_ports(self):
        for name in ["COM", "COM0", "COM01", "COM2:", "COM12 /", "COM7&echo", "/dev/cu.usb"]:
            with self.subTest(name=name), self.assertRaises(ValueError):
                flasher.find_display({}, flasher.serial_ports(report((name, BRIDGE))))
        with self.assertRaises(ValueError):
            flasher.serial_ports(report(("COM11", BRIDGE), ("com11", BRIDGE)))
        self.scans = iter([EMPTY, report(("COM12", BRIDGE)), report(("COM11", BRIDGE))])
        with self.assertRaisesRegex(ValueError, "changed"):
            self.execute()
        self.assertFalse(self.uploads)


class WindowsDownloads(unittest.TestCase):
    @patch.object(flasher, "WINDOWS", True)
    def test_install_prompt_defaults_to_no_and_rejects_dialog_errors(self):
        user32 = Mock()
        user32.MessageBoxW.side_effect = [0, 7, 6]
        with patch("ctypes.WinDLL", return_value=user32, create=True):
            for expected in (False, False, True):
                self.assertIs(flasher.confirm("Check the display.", "Install", "review"), expected)
        _, message, _, flags = user32.MessageBoxW.call_args.args
        self.assertIn("Install?", message)
        self.assertEqual(flags & 0x10F, 0x104)

    def test_build_only_never_enters_the_usb_flow(self):
        with tempfile.TemporaryDirectory() as folder:
            cache = Path(folder)
            build = Mock(returncode=0)
            build.poll.return_value = 0
            with patch.object(flasher, "WINDOWS", True), patch("sys.argv", ["flasher", "--build-only"]), \
                    patch.dict("os.environ", {"LOCALAPPDATA": str(cache)}), \
                    patch.object(flasher, "lock_session"), patch.object(flasher, "guide") as usb, \
                    patch.object(flasher, "prepare", return_value=["cli", cache / "config"]), \
                    patch.object(flasher, "check_windows_build") as checked, \
                    patch.object(subprocess, "run"), patch.object(subprocess, "Popen") as proc, \
                    patch("sys.stdin.isatty", return_value=True):
                proc.return_value.__enter__.return_value = build
                flasher.run()
            checked.assert_called_once()
            usb.assert_not_called()
            self.assertIn("compile", proc.call_args.args[0])

    def test_reviewed_script_and_pins(self):
        check_public_path("tools/flash_windows.cmd")
        for name in ("tools/windows/Flasher.cs", "tools/windows/Setup.wxs", "tools/windows/build.cmd"):
            check_public_path(name)
        for name in ("tools/windows/Extra.cs", "tools/windows/Extra.wxs", "run.cmd", "tools/extra.cmd", "tools/driver.ps1", "tools/setup.exe"):
            with self.assertRaises(SystemExit):
                check_public_path(name)
        script = (flasher.ROOT / "tools/flash_windows.cmd").read_text()
        self.assertRegex(script, r'set "sha=[a-f0-9]{64}"')
        self.assertLess(script.index("Get-FileHash"), script.index("tar.exe"))
        self.assertNotIn("ExecutionPolicy", script)
        win = tomllib.loads((flasher.ROOT / "tools/flasher_windows.toml").read_text())
        mac = tomllib.loads((flasher.ROOT / "tools/flasher.toml").read_text())
        self.assertEqual(set(win), set(mac))
        for path, pins in win.items():
            self.assertEqual(set(pins), {"win64"})
            url, digest = pins["win64"]
            self.assertTrue(url.startswith(("https://github.com/arduino/", "https://github.com/espressif/",
                                            "https://downloads.arduino.cc/")))
            self.assertRegex(digest, "^[0-9a-f]{64}$")
            if "both" in mac[path]:
                self.assertEqual(pins["win64"], mac[path]["both"])

    def test_windows_build_has_no_upload(self):
        cmd = flasher.windows_build(["arduino-cli.exe"], "2")
        self.assertIn("compile", cmd)
        self.assertIn(flasher.FQBN, cmd)
        self.assertNotIn("upload", cmd)
        self.assertNotIn("--port", cmd)
        self.assertTrue(any("partitions_touch.csv" in str(arg) for arg in cmd))


if __name__ == "__main__":
    unittest.main()
