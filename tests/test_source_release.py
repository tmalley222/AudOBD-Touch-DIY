"""Small checks for the source download. No boards, credentials or network needed."""
import unittest
from pathlib import Path
import subprocess
import tempfile
from unittest.mock import patch
import zlib

from tools.check import ROOT, SCREENS, check_history, check_public_file, check_screen, package_source


def chunk(name, payload):
    data = name + payload
    return len(payload).to_bytes(4, "big") + data + zlib.crc32(data).to_bytes(4, "big")


class ReleaseScreens(unittest.TestCase):
    def test_originals_and_rejected_metadata(self):
        for screen in sorted(SCREENS):
            with self.subTest(screen=screen):
                image = (ROOT / "docs/screens" / f"{screen}.png").read_bytes()
                check_screen(screen, image)
                metadata = chunk(b"tEXt", b"Example\0synthetic")
                for invalid in (image + b"extra", image[:-12], image[:33] + metadata + image[33:]):
                    with self.assertRaises(SystemExit):
                        check_screen(screen, invalid)

    def test_screens_are_the_only_packaged_art(self):
        actual = {p.stem for p in (ROOT / "docs/screens").glob("*.png")}
        self.assertEqual(actual, SCREENS)


class ReleaseContents(unittest.TestCase):
    def test_refuses_private_paths_and_extra_data_files(self):
        for name in ("../README.md", "/tmp/export.md", "tools/../notes.md", ".env",
                     "docs/screens/extra.png", "signals/drive.json", "tests/trip.gpx",
                     "suite/Drives/log.md", "firmware/audobd/build/result.h",
                     "tools/.git/config.py", ".github/workflows/upload.yml"):
            with self.subTest(name=name), self.assertRaises(SystemExit):
                check_public_file(name, b"private data")

    def test_refuses_identifiers_in_source_text(self):
        samples = [
            b"driver" + b"@" + b"example.invalid",
            b"/Use" + b"rs/example/log.txt",
            b"gh" + b"p_" + b"x" * 36,
            b"WA" + b"U" + b"0" * 14,
            b"latitude=" + b"12.345678",
            b":".join([b"ab"] * 6),
            b"-".join([b"ab"] * 6),
            b"api_key=" + b"'example-value'",
            b"Authorization: " + b"Bearer " + b"x" * 32,
            b"binary\0data",
        ]
        for index, sample in enumerate(samples):
            with self.subTest(number=index), self.assertRaises(SystemExit):
                check_public_file("docs/guide.md", sample)

    def test_history_checks_removed_file_contents(self):
        with tempfile.TemporaryDirectory() as tmp, patch("tools.check.ROOT", Path(tmp)):
            def git(*args):
                subprocess.run(["git", "-c", "user.name=Example", "-c", "user.email=test.invalid",
                                "-c", "commit.gpgSign=false", "-c", "core.hooksPath=/dev/null",
                                *args], cwd=tmp, check=True, stdout=subprocess.DEVNULL)
            git("init", "-q", "--template=", "-b", "main")
            file = Path(tmp) / "README.md"
            file.write_bytes(b"example" + b"@" + b"example.invalid\n")
            git("add", "README.md")
            git("commit", "-qm", "first")
            file.write_bytes(b"safe\n")
            git("commit", "-qam", "second")
            with self.assertRaisesRegex(SystemExit, "privacy rule"):
                check_history()

    def test_rejects_mobile_projects_and_renamed_copies(self):
        for name in ("APP/ios/main.swift", "client/Ios/Config.json", "extra/Board.Xcodeproj/project.pbxproj",
                     "Extras/mobile.IPA", "docs/iphone.md", "Helper.swift", "Foo.appex/version",
                     "private/Widget/file", "mobile/PrivacyInfo.xcprivacy", "tests/swift/Recorder.swift"):
            with self.subTest(name=name), self.assertRaises(SystemExit):
                check_public_file(name, b"")
        with self.assertRaises(SystemExit):
            check_public_file("suite/macOS/Sources/Flasher/Copied.swift", b"import " + b"WidgetKit\n")
        check_public_file("suite/macOS/Sources/Flasher/Engine.swift", b"import Foundation\n")
        check_public_file("firmware/audobd/phone.cpp", b"// Bluetooth transport")

    def test_refuses_archive_before_writing_mobile_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            destination = Path(tmp) / "download.zip"
            with self.assertRaises(SystemExit):
                package_source({"unexpected/Companion.ipa": (0o100644, b"")}, destination)
            self.assertFalse(destination.exists())


if __name__ == "__main__":
    unittest.main()
