"""Exercise the generated preview against a fake car, clock and display."""
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(shutil.which("clang++"), "Requires clang++")
class SyntheticPreview(unittest.TestCase):
    def test_simulation_remains_separate(self):
        out = ROOT / "build/preview-test"
        out.parent.mkdir(exist_ok=True)
        subprocess.run(["clang++", "-std=c++17", "-O0", "-fsanitize=address,undefined",
                        "-fno-sanitize-recover=all", "-DAUDOBD_TOUCH=1", "-DAUDOBD_MONITOR=1",
                        "-Itests/native/preview_stubs", "-Ifirmware/audobd",
                        "tests/native/test_preview_touch.cpp", "firmware/audobd/preview.cpp",
                        "-o", out], cwd=ROOT, check=True)
        subprocess.run([out], cwd=ROOT, check=True, timeout=120)
