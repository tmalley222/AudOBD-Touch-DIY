"""Check the native Vehicle Monitor interface and the production demo replay."""
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE = ROOT / 'firmware/audobd'
NATIVE = ROOT / 'tests/native'


@unittest.skipUnless(shutil.which('clang++'), 'Requires clang++')
class VehicleMonitor(unittest.TestCase):
    def run_display(self, name, *sources):
        out = ROOT / 'build/native-monitor'
        out.mkdir(parents=True, exist_ok=True)
        binary = out / name
        subprocess.run([
            'clang++', '-std=c++17', '-O0', '-fsanitize=address,undefined',
            '-fno-sanitize-recover=all', '-DAUDOBD_TOUCH=1', '-DAUDOBD_MONITOR=1',
            '-I', str(NATIVE / 'nav_stubs'), '-I', str(FIRMWARE), *map(str, sources),
            str(FIRMWARE / 'touch_data.cpp'), '-o', str(binary)
        ], check=True)
        # The full audit draws over 6,000 frames under both sanitizers.
        limit = 420 if name == "monitor_audit" else 180
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=limit)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def test_native_display(self):
        result = self.run_display('test_monitor', NATIVE / 'test_monitor.cpp',
                                  FIRMWARE / 'touch_gfx.cpp')
        self.assertIn('monitor: ok, 180 layout states, 103 reading details', result)

    def test_monitor_regressions(self):
        result = self.run_display('monitor_regressions', NATIVE / 'test_monitor_regressions.cpp',
                                  NATIVE / 'monitor_bounds.cpp')
        self.assertIn('monitor regressions: ok', result)
        profile = result.split('profile ')[1].splitlines()[0]
        # A profile is 146 bytes encoded as hexadecimal on the wire.
        self.assertRegex(profile, r"^[0-9A-Fa-f]{292}$")

    def test_screen_bounds_and_refresh(self):
        result = self.run_display('monitor_audit', NATIVE / 'monitor_audit.cpp',
                                  NATIVE / 'monitor_bounds.cpp', FIRMWARE / 'preview.cpp')
        self.assertIn('overlap=0 cache=0 targets=0 room=0', result)


if __name__ == '__main__':
    unittest.main()
