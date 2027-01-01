"""Validate the source checkout, local documentation and (optionally) Git's exact index."""
from __future__ import annotations

import argparse
import csv
import hashlib
import tempfile
import zipfile
import zlib
import io
import json
from pathlib import Path
import re
import subprocess
import sys
import tomllib
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
SKETCH = ROOT / "firmware/audobd"
SCREENS = {"cx-first", "cx-setup", "cx-confirm", "cx-live", "cx-connection", "grid-edit", "temps-rewind"}


def require(condition: bool, message: str):
    if not condition:
        raise SystemExit(message)


def check_public_path(name: str):
    """Review new file types and export locations before publishing them."""
    require(re.fullmatch(r"[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*", name) and
            not {".", "..", ".git"}.intersection(name.lower().split("/")),
            "Unexpected release path")
    special = {
        ".gitattributes", ".gitignore", "LICENSE", "release.toml", "tools/flash_windows.cmd",
        "tools/windows/Flasher.cs", "tools/windows/Setup.wxs", "tools/windows/build.cmd", "tests/windows/WindowTests.cs",
        ".github/ISSUE_TEMPLATE/config.yml", "suite/Cargo.lock",
        "signals/catalogue.json", "signals/settings.json",
        "firmware/audobd/partitions_touch.csv", "third-party/Sofia-Sans-OFL.txt",
        *(f"docs/screens/{screen}.png" for screen in SCREENS),
    }
    roots = {"docs", "experiments", "firmware", "signals", "suite", "tests", "tools"}
    extensions = {".c", ".cpp", ".h", ".inc", ".ino", ".ld", ".md", ".py",
                  ".rs", ".sh", ".swift", ".toml"}
    source = Path(name)
    allowed_doc = source.suffix == ".md" and (len(source.parts) == 1 or
                  name.startswith(".github/ISSUE_TEMPLATE/") or name == ".github/pull_request_template.md")
    require(name in special or allowed_doc or
            (source.parts[0] in roots and source.suffix in extensions),
            f"Unexpected release file type or location: {name}")
    path = name.replace("\\", "/").casefold()
    parts = path.split("/")
    require(not set(parts).intersection({"build", "target", "drives", "backups", "logs", "private",
                                         "credentials", "secrets", "exports", "recordings", ".build"}),
            f"Private or generated directory: {name}")
    private = {"app", "ios", "iphone", "widget", "uitests", "payload", "xcuserdata",
               "deriveddata", ".swiftpm", "iphone.md", "run_recorder.py", "run_transport.py"}
    suffixes = (".ipa", ".xcodeproj", ".xcworkspace", ".xcarchive", ".xcscheme",
                ".pbxproj", ".app", ".appex", ".xcassets", ".xcprivacy",
                ".entitlements", ".mobileprovision", ".storyboard", ".swiftmodule")
    require(not any(p in private or p.endswith(suffixes) for p in parts),
            f"Companion or mobile build file excluded from public releases: {name}")
    if path.endswith(".swift"):
        require(path in {"suite/macos/package.swift", "tools/mac/flasher.swift", "tools/mac/session.swift",
                         "tools/mac/icon.swift", "tools/mac/disk.swift", "tests/mac/windowtests.swift"} or
                path.startswith(("suite/macos/sources/flasher/", "suite/macos/tests/flashertests/")),
                f"Unexpected Swift source outside the reviewed Mac projects: {name}")


def check_public_file(name: str, data: bytes):
    check_public_path(name)
    require(not re.search(rb"(?m)^\s*(?:@testable\s+)?import\s+(?:UIKit|WidgetKit|ActivityKit)\b"
                          rb"|SDKROOT\s*=\s*iphoneos|com\.apple\.product-type\.app-extension",
                          data, re.I), f"Review possible mobile app content in {name}")

    if name in {f"docs/screens/{screen}.png" for screen in SCREENS}:
        check_screen(name, data)
        return
    require(b"\0" not in data, f"Unexpected binary {name}")
    text = data.decode("utf-8")
    flags = [
        r"(?:/Use[r]s/|/hom[e]/|[A-Za-z]:\\Users\\)[^/\s\\]+",
        r"-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----",
        r"\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{32,}|AKIA[A-Z0-9]{16})\b",
        r"\b(?:WAU|WUA|WA1|WVW)[A-HJ-NPR-Z0-9]{14}\b",
        r"\bDEVELOPMENT_TEAM\s*=\s*[\x22']?[A-Z0-9]{10}\b",
        r"(?i)(?<![a-f0-9:])(?!(?:02:00:00:00:|00:00:00:00:00:00|ff:ff:ff:ff:ff:ff))(?:[a-f0-9]{2}:){5}[a-f0-9]{2}\b",
        r"(?i)\b[A-Z0-9._%+-]+@[A-Z0-9.-]+\.[A-Z]{2,}\b",
        r"(?i)https?://[^/\s@]+:[^/\s@]+@",
        r"(?i)\b(?:latitude|longitude|lat|lng|lon)[\s\x22':=]{1,8}-?\d{1,3}\.\d{4,}",
        r"(?i)(?:^|\n)version https://git-lfs\.github\.com/spec/",
        r"(?i)\b(?:client_secret|api[_-]?key|password|access_token|private_key)\b[\x22']?\s*[:=]\s*[\x22'][^\s\x22']{6,}",
        r"(?i)\bauthorization\s*:\s*(?:basic|bearer)\s+[A-Za-z0-9_.+/=-]{8,}",
        r"(?i)\b(?:ASIA[A-Z0-9]{16}|AIza[A-Za-z0-9_-]{35}|sk-(?:proj-)?[A-Za-z0-9_-]{24,})\b",
        r"(?i)\bvin[\s\x22':=]{1,8}[A-HJ-NPR-Z0-9]{17}\b",
        r"(?i)(?<![a-f0-9-])(?!(?:02-00-00-00-00-))(?:[a-f0-9]{2}-){5}[a-f0-9]{2}\b",
    ]
    for number, flag in enumerate(flags, 1):
        require(not re.search(flag, text), f"Review privacy rule {number} in {name}")


def check_history():
    # Check old contents even if a later commit removed or renamed the file.
    require(git("rev-parse", "--is-shallow-repository").strip() == b"false",
            "Use a full clone to check release history")
    seen = set()
    for tree in set(git("log", "--all", "--format=%T").splitlines()):
        pending = []
        for record in git("ls-tree", "-rz", tree.decode()).split(b"\0")[:-1]:
            meta, raw = record.split(b"\t", 1)
            mode, kind, oid = meta.split()
            require(kind == b"blob" and mode in (b"100644", b"100755"),
                    "Unexpected file mode in history")
            if (raw, oid) not in seen:
                seen.add((raw, oid))
                pending.append((raw.decode(), oid))
        if not pending:
            continue
        data = git("cat-file", "--batch", data=b"\n".join(oid for _, oid in pending) + b"\n")
        objects = io.BytesIO(data)
        for name, oid in pending:
            actual, kind, size = objects.readline().split()
            require(actual == oid and kind == b"blob", "Unreadable historical object")
            check_public_file(name, objects.read(int(size)))
            require(objects.read(1) == b"\n", "Incomplete historical object")
    print(f"Checked {len(seen)} historical file versions against the source privacy rules")


def check_sources():
    for name in ("app", "ios", "tests/swift", "docs/iphone.md"):
        require(not (ROOT / name).exists(), f"Keep {name} outside the release checkout")
    for script in ("gen", "settings_contract", "release_stamp"):
        subprocess.run([sys.executable, "-X", "utf8", "-B", f"tools/{script}.py", "--check"], cwd=ROOT, check=True)
    catalogue = json.loads((ROOT / "signals/catalogue.json").read_text())
    header = (SKETCH / "signals.inc").read_text()
    require(f'#define CATALOGUE_HASH {catalogue["catalogue_hash"]}u' in header, "Catalogue mismatch")
    reader = (ROOT / "suite/engine/src/suite/recording.rs").read_text()
    require(f'CURRENT: u32 = {catalogue["catalogue_hash"]};' in reader, "Review Suite catalogue support")
    table = (SKETCH / "partitions_touch.csv").read_text()
    rows = [r for r in csv.reader(io.StringIO(table), skipinitialspace=True) if r and not r[0].startswith("#")]
    parts = [(r[0], int(r[3], 0), int(r[4], 0)) for r in rows]
    expected = [("nvs", 0x9000, 0x5000), ("otadata", 0xe000, 0x2000),
                ("app0", 0x10000, 0x1c0000), ("app1", 0x1d0000, 0x1c0000),
                ("clip", 0x390000, 0x70000)]
    require(parts == expected, "Review the Touch flash layout")
    require('CX_ADDRESS' not in (SKETCH / "link.h").read_text(), "Unexpected adapter default")
    for path in SKETCH.iterdir():
        if path.suffix in {".cpp", ".inc", ".ino"}:
            require(not re.search(r"\bphoneBegin\s*\(\s*\)\s*;", path.read_text()),
                    "Keep the phone server disabled in the standalone gauge")
    require('#define AUDOBD_SIGNED_DISTRIBUTION 0' in (SKETCH / "update.cpp").read_text(),
            "Expected USB-only source build")
    for p in [*ROOT.glob("signals/*.toml"), ROOT / "release.toml",
              ROOT / "suite/Cargo.toml", ROOT / "suite/engine/Cargo.toml", ROOT / "suite/Cargo.lock"]:
        tomllib.loads(p.read_text())
    require("pub const USB_TRIAL_APPROVED: bool = false;" in
            (ROOT / "suite/engine/src/release.rs").read_text(), "Review demo hardware policy")
    for name, digest in (
        ("LICENSE", "ffcca38841adb694b6f380647e15f17c446a4d1656fed51a1e2041d064c94cc8"),
        ("third-party/Sofia-Sans-OFL.txt", "062921eb9bbe83c9a28723b6a4b642da6f4b5c1b9789bd28fbe0c2c249b11365"),
    ):
        require(hashlib.sha256((ROOT / name).read_bytes()).hexdigest() == digest,
                f"Review changed license text in {name}")
    print(f'Checked {len(catalogue["signals"])} signal definitions, partitions and licenses')


def check_docs():
    files = [*ROOT.glob("*.md"), *ROOT.glob("docs/*.md"), *ROOT.glob(".github/**/*.md"),
             *ROOT.glob("suite/*.md"), *ROOT.glob("experiments/*/*.md")]
    count = 0
    for doc in files:
        body = doc.read_text()
        require(body.count("```") % 2 == 0, f"Unclosed code fence in {doc.name}")
        for dest in re.findall(r"\]\(([^)]+)\)", body):
            link = urlsplit(dest)
            if link.scheme:
                require(link.scheme == "https" and link.hostname, f"Expected HTTPS in {doc.name}")
                continue
            path = (doc.parent / unquote(link.path)).resolve() if link.path else doc
            require(path.is_relative_to(ROOT) and path.exists(), f"Broken link in {doc.name} to {dest}")
            count += 1
    for name in SCREENS:
        require((ROOT / f"docs/screens/{name}.png").is_file(), f"Missing screenshot {name}")
    print(f"Checked {len(files)} Markdown files and {count} local links")


def git(*args: str, data=None):
    return subprocess.run(["git", *args], cwd=ROOT, check=True, input=data, stdout=subprocess.PIPE).stdout


def check_screen(name, data):
    """Allow only the display renderer's native PNG structure. Inspect pixels separately."""
    require(data.startswith(b"\x89PNG\r\n\x1a\n"), f"Expected PNG in {name}")
    pos, chunks = 8, []
    while pos < len(data):
        size = int.from_bytes(data[pos:pos + 4], "big")
        kind = data[pos + 4:pos + 8]
        end = pos + size + 12
        require(end <= len(data) and kind in {b"IHDR", b"IDAT", b"IEND"},
                f"Unexpected PNG data in {name}")
        require(zlib.crc32(data[pos + 4:end - 4]) == int.from_bytes(data[end - 4:end], "big"),
                f"Damaged PNG in {name}")
        if kind == b"IHDR":
            require(size == 13 and data[pos + 8:pos + 16] == bytes.fromhex("00000140000000f0"),
                    f"Expected 320x240 display image in {name}")
        if kind == b"IEND":
            require(size == 0 and end == len(data), f"Trailing data in {name}")
        chunks.append(kind)
        pos = end
    require(chunks[:1] == [b"IHDR"] and chunks[-1:] == [b"IEND"] and
            set(chunks[1:-1]) == {b"IDAT"}, f"Incomplete PNG in {name}")


def check_index():
    entries = git("ls-files", "--stage", "-z").split(b"\0")[:-1]
    require(entries, "Git index is empty")
    require(not git("ls-files", "--cached", "--ignored", "--exclude-standard"),
            "Review tracked files that match ignore rules")
    paths, ids, modes = [], [], []
    for entry in entries:
        meta, raw = entry.split(b"\t", 1)
        mode, oid, stage = meta.split()
        name = raw.decode()
        check_public_path(name)
        require(mode in (b"100644", b"100755") and stage == b"0", f"Unexpected Git entry {name}")
        require(not re.search(r"(?:^|/)(?:\.env|\.tools|build|target|xcuserdata|DerivedData|Drives|Backups|\.build)(?:/|$)|(?:\.bin|\.elf|\.aod|\.aobbackup|\.audobd|\.p12|\.p8|\.pem|\.mobileprovision|\.jsonl|\.gpx|\.zip|\.log|\.sqlite|\.step|\.stl|\.keystore|\.xcconfig|\.pfx|\.key|\.db|\.kml|\.mov|\.dmg|\.ipa|\.3mf)$", name, re.I),
                f"Private or generated path {name}")
        require(not (ROOT / name).is_symlink() and (ROOT / name).resolve().is_relative_to(ROOT),
                f"Unexpected link in {name}")
        require(not re.search(r"[\x00-\x1f\\:]|(?:^|/)\.env(?:\.|$)|(?:\.csv|\.txt)$", name, re.I)
                or name in {"firmware/audobd/partitions_touch.csv", "third-party/Sofia-Sans-OFL.txt"},
                f"Review data file or unusual name {name}")
        if name == "tools/flash_mac.sh":
            require(mode == b"100755", "Keep the Mac flasher executable in the download")
        modes.append(int(mode, 8))
        paths.append(name)
        ids.append(oid)
    blobs = io.BytesIO(git("cat-file", "--batch", data=b"\n".join(ids) + b"\n"))
    require(len(set(name.casefold() for name in paths)) == len(paths), "Case-insensitive path collision")
    snapshot = {}
    for name, oid, mode in zip(paths, ids, modes):
        actual, kind, size = blobs.readline().split()
        require(actual == oid and kind == b"blob", f"Unreadable object {name}")
        b = blobs.read(int(size))
        require(blobs.read(1) == b"\n", f"Unexpected Git stream for {name}")
        require((ROOT / name).read_bytes() == b, f"Unstaged changes in {name}")
        check_public_file(name, b)
        snapshot[name] = (mode, b)
    print(f"Checked {len(entries)} indexed files against the working tree and privacy rules")
    return snapshot


def package_source(snapshot, destination, *, mac=False, windows=False):
    """Check an exact copy without Git, then write only the reviewed source bytes."""
    require(destination.suffix == ".zip" and not destination.exists(), "Choose a new .zip file")
    require(not destination.resolve().is_relative_to(ROOT), "Keep the ZIP outside the checkout")
    with tempfile.TemporaryDirectory(prefix="AudOBD source ") as tmp:
        root = Path(tmp)
        for name, (mode, data) in snapshot.items():
            check_public_file(name, data)
            path = root / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(data)
            path.chmod(mode & 0o777)
        subprocess.run([sys.executable, "-B", "tools/check.py"], cwd=root, check=True)
    require(not (mac and windows), "Choose a single launcher")
    if windows:
        # Explorer launches the same reviewed script with native line endings.
        mode, script = snapshot["tools/flash_windows.cmd"]
        require(b"\r" not in script and script.isascii(), "Expected ASCII Windows launcher with LF in Git")
        snapshot = {**snapshot, "AudOBD-Flasher.cmd": (mode, script.replace(b"\n", b"\r\n"))}
    if mac:
        # Finder launches .command files. Only duplicate the reviewed executable
        # script after checking the entire source tree. No prebuilt firmware.
        launcher = snapshot["tools/flash_mac.sh"]
        require(launcher[0] == 0o100755, "Mac launcher must be executable")
        snapshot = {**snapshot, "AudOBD-Flasher.command": launcher}
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as archive:
        for name, (mode, data) in sorted(snapshot.items()):
            entry = zipfile.ZipInfo("AudOBD-Touch/" + name, (2026, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = mode << 16
            archive.writestr(entry, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(buf) as archive:
        require(len(archive.namelist()) == len(snapshot), "Wrong archive size")
        for name, (_, data) in snapshot.items():
            require(archive.read("AudOBD-Touch/" + name) == data, f"ZIP mismatch in {name}")
    with destination.open("xb") as output:
        output.write(buf.getvalue())
    print(f"{hashlib.sha256(buf.getvalue()).hexdigest()}  {destination.name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--history", action="store_true", help="Check all reachable file versions in a full local clone")
    parser.add_argument("--index", action="store_true", help="Also check every indexed Git blob")
    archives = parser.add_mutually_exclusive_group()
    archives.add_argument("--mac-zip", type=Path, help="Package checked source with a Finder launcher")
    archives.add_argument("--windows-zip", type=Path, help="Package checked source with a Windows launcher")
    archives.add_argument("--source-zip", type=Path, help="Check and package only indexed source files")
    args = parser.parse_args()
    if args.history:
        check_history()
    check_sources()
    check_docs()
    output = args.source_zip or args.mac_zip or args.windows_zip
    if args.index or output:
        snapshot = check_index()
        if output:
            package_source(snapshot, output, mac=bool(args.mac_zip), windows=bool(args.windows_zip))
