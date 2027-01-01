"""Wrap the verified Mac application in a read-only Finder disk image (dmgbuild 2)."""
from pathlib import Path
import argparse
import subprocess
import tempfile

import dmgbuild
import build_mac_app


def disk(app, output):
    app = app.resolve()
    output = output.resolve()
    if app.name != 'AudOBD Flasher.app' or output.exists() or output.suffix != '.dmg':
        raise SystemExit("Supply the verified app and a new .dmg destination.")
    build_mac_app.verify(app)
    with tempfile.TemporaryDirectory() as directory:
        template = Path(__file__).parent / "mac/Disk.swift"
        subprocess.run(["xcrun", "swift", template.resolve()], cwd=directory, check=True)
        dmgbuild.build_dmg(str(output), "AudOBD Flasher", settings={
            "files": [str(app)], "symlinks": {"Applications": "/Applications"},
            "background": str(Path(directory) / "Install.png"),
            "icon": str(app / "Contents/Resources/AppIcon.icns"),
            "window_rect": ((180, 150), (620, 374)), "icon_size": 104, "text_size": 13,
            "icon_locations": {app.name: (151, 190), "Applications": (469, 190)},
            "format": "UDZO", "filesystem": "HFS+",
        })
    subprocess.run(["hdiutil", "verify", output], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    disk(options.app, options.output)
