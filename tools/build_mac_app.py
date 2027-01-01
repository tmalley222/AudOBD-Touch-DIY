"""Make a universal Finder app using only the checked DIY source and the published display render."""
from pathlib import Path
import argparse
import hashlib
import os
import plistlib
import shutil
import stat
import subprocess
import tempfile
import zipfile

import check

TITLE = "AudOBD Flasher"
BINARY = "AudOBDFlasher"
ART_SHA = "524855d83c4ae5d63f4e9728df476a91c6595de77eb457a002583d4feb4da015"


def run(*args, cwd=None):
    subprocess.run(args, cwd=cwd, check=True)


def artwork(source, output):
    if source:
        output.write_bytes(source.read_bytes())
    else:
        run("/usr/bin/curl", "-qfsSL", "--proto", "=https", "--proto-redir", "=https", "--max-time", "45",
            "--output", output, "https://audobd.pages.dev/media/fit.webp")
    check.require(hashlib.sha256(output.read_bytes()).hexdigest() == ART_SHA, "Unexpected display illustration")


def verify(bundle):
    run("/usr/bin/codesign", "--verify", "--strict", "--all-architectures", bundle)
    run("xcrun", "lipo", bundle / "Contents/MacOS" / BINARY, "-verify_arch", "arm64", "x86_64")
    run("/usr/bin/plutil", "-lint", bundle / "Contents/Info.plist")


def archive(bundle, dest):
    files = sorted(p for p in bundle.rglob("*") if p.is_file())
    allowed = {"Info.plist", "_CodeSignature/CodeResources", "MacOS/" + BINARY, "Resources/AppIcon.icns",
               "Resources/Touch.webp", "Resources/Touch.zip"}
    check.require({str(p.relative_to(bundle / "Contents")) for p in files} == allowed,
                  "Unexpected files in the application")
    check.require(not any(p.is_symlink() for p in bundle.rglob("*")), "Link in bundle")
    with zipfile.ZipFile(dest, "x") as z:
        for file in files:
            data = file.read_bytes()
            check.require(b"/Use" + b"rs/" not in data and b"/private/var/folders/" not in data,
                          f"Local build path in {file.name}")
            info = zipfile.ZipInfo(str(file.relative_to(bundle.parent)), (2027, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = (stat.S_IFREG | (0o755 if file.name == BINARY else 0o644)) << 16
            z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)


def build(destination, image, identity):
    check.require(not destination.is_relative_to(check.ROOT), "Choose an output folder outside the checkout")
    check.require(not destination.exists(), "Use a new output directory")
    if identity:
        check.require(identity.startswith("Developer ID Application: "), "Specify a Developer ID Application identity")
    check.check_history()
    snapshot = check.check_index()
    with tempfile.TemporaryDirectory(prefix="AudOBD-Mac-") as temp:
        work = Path(temp)
        app = work / (TITLE + ".app")
        resources = app / "Contents/Resources"
        resources.mkdir(parents=True)
        mac = app / "Contents/MacOS"
        mac.mkdir()
        check.package_source(snapshot, resources / "Touch.zip")
        artwork(image, resources / "Touch.webp")
        # Compile the exact reviewed bytes. Do not link the separate Suite or
        # include existing build directories, user settings or private keys.
        for file in ("Flasher.swift", "Session.swift", "Icon.swift"):
            (work / file).write_bytes(snapshot["tools/mac/" + file][1])
        run("xcrun", "swift", "Icon.swift", "AppIcon.iconset", cwd=work)
        run("/usr/bin/iconutil", "-c", "icns", "AppIcon.iconset", "-o", resources / "AppIcon.icns", cwd=work)
        slices = []
        for arch in ("arm64", "x86_64"):
            dest = work / arch
            run("xcrun", "swiftc", "-parse-as-library", "-O", "-whole-module-optimization",
                "-target", arch + "-apple-macosx14.0", "-module-name", BINARY,
                "Session.swift", "Flasher.swift", "-o", dest, cwd=work)
            slices.append(dest)
        run("xcrun", "lipo", "-create", *slices, "-output", mac / BINARY)
        (mac / BINARY).chmod(0o755)
        info = dict(CFBundleDevelopmentRegion="en", CFBundlePackageType="APPL", CFBundleName=TITLE,
                    CFBundleDisplayName=TITLE, CFBundleExecutable=BINARY, CFBundleIconFile="AppIcon",
                    CFBundleIdentifier="org.audobd.touch.diy-flasher", CFBundleShortVersionString="0.2.0",
                    CFBundleVersion="2", CFBundleInfoDictionaryVersion="6.0", NSHighResolutionCapable=True,
                    LSMinimumSystemVersion="14.0", NSPrincipalClass="NSApplication",
                    NSHumanReadableCopyright="AudOBD Touch")
        (app / "Contents/Info.plist").write_bytes(plistlib.dumps(info))
        for file in app.rglob("*"):
            file.chmod(0o755 if file.is_dir() or file.name == BINARY else 0o644)
        run("/usr/bin/codesign", "--force", "--options", "runtime", "--sign", identity or "-",
            "--timestamp" if identity else "--timestamp=none", app)
        verify(app)
        zipped = work / "AudOBD-Flasher-Mac.zip"
        archive(app, zipped)
        extracted = work / "Finder test"
        run("/usr/bin/ditto", "-x", "-k", zipped, extracted)
        check.require([x.name for x in extracted.iterdir()] == [app.name], "ZIP needs exactly one app")
        restored = extracted / app.name
        check.require(os.access(restored / "Contents/MacOS" / BINARY, os.X_OK), "Executable permission lost")
        for folder in [restored, *restored.rglob("*")]:
            if folder.is_dir():
                folder.chmod(0o755)
        verify(restored)
        digest = hashlib.sha256(zipped.read_bytes()).hexdigest()
        destination.mkdir(parents=True)
        shutil.copytree(restored, destination / app.name)
        shutil.copyfile(zipped, destination / zipped.name)
        (destination / "SHA256SUMS.txt").write_text(f"{digest}  {zipped.name}\n")
        print(digest, zipped.name)
        print("Developer ID build awaiting notarization." if identity else "Local ad hoc build. Not notarized.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--artwork", type=Path, help="Offline copy of the pinned fit.webp from the site")
    parser.add_argument("--identity", help="Optional Developer ID Application signing identity")
    args = parser.parse_args()
    build(args.output.resolve(), args.artwork, args.identity)
