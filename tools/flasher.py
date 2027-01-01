"""Prepare a private toolchain, build AudOBD Touch, optionally install it."""
import argparse
import csv
import errno
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import secrets
import signal
import subprocess
import sys
import tempfile
import time
import tomllib

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = sys.platform == "win32"
PINS = ROOT / "tools" / ("flasher_windows.toml" if WINDOWS else "flasher.toml")
SYSTEM = Path(os.environ["SystemRoot"]) / "System32" if WINDOWS else Path("/usr/bin")
EXE = ".exe" if WINDOWS else ""
FQBN = "esp32:esp32:esp32:PartitionScheme=custom"
BRIDGE = ("0x1a86", "0x7523")


class AppChannel:
    """Private pipes between the desktop window and this one setup session."""
    def __init__(self, reader, writer):
        self.reader, self.writer = reader, writer
        self.stage = None

    def send(self, stage, **fields):
        self.stage = stage
        print(json.dumps(dict(stage=stage, **fields)), file=self.writer, flush=True)

    def ask(self, stage, **fields):
        # A double click or buffered reply to Find cannot authorize Install.
        token = secrets.token_hex(16)
        self.send(stage, token=token, **fields)
        return self.reader.readline(80) == f"{stage} {token}\n"


window = None


def status(stage, **fields):
    if window is not None:
        window.send(stage, **fields)


def failure(error):
    """Keep paths, serial numbers and compiler output out of customer messages."""
    if window is None:
        return
    if isinstance(error, OSError) and error.errno == errno.ENOSPC:
        status("error", label="Your computer is out of space. Free up space and try again.")
    elif window.stage == "check":
        status("error", label="The project check failed. Get a fresh copy of AudOBD Flasher.")
    elif window.stage == "package" and "verification" in str(error):
        status("error", label="A download failed verification. Flasher discarded it. Check your connection and retry.")
    elif window.stage in {"connect", "retry", "unplug", "scan"}:
        status("error", label="Couldn’t identify a single CH340 adapter. Unplug all USB serial devices, then start over with just the E32R28T.")


def cancelled(signum, frame):
    # Let TemporaryDirectory clean up an interrupted download.
    raise KeyboardInterrupt


def download(url, expected, archive):
    subprocess.run([str(SYSTEM / ("curl" + EXE)), "-q", "--proto", "=https", "--proto-redir", "=https",
                    "-fL", "--retry", "3", "--connect-timeout", "20", "--max-time", "1800",
                    "-sS" if WINDOWS else "-#", "-o", archive, url], check=True)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != expected:
            raise SystemExit("A download failed verification. Reopen the flasher to retry.")


def prepare(cache, arch):
    # Cache only completed extractions, never a partial download. An interrupted
    # first launch reuses all packages already verified for this manifest.
    manifest = PINS.read_bytes()
    # The Windows compiler expands relative include paths before opening headers.
    # Keep the path short even with the default Windows path length limit.
    tag = hashlib.sha256(manifest).hexdigest()
    tools = cache / (tag[:12] if WINDOWS else arch + "-" + tag[:16])
    packages = tomllib.loads(manifest.decode())
    for index, (name, pins) in enumerate(packages.items(), 1):
        url, digest = pins.get("both") or pins[arch]
        target = tools / name
        label = "Arduino CLI" if name == "bin" else target.parent.name
        required = {"Arduino CLI": "arduino-cli", "esp32": "platform.txt", "esp32-libs": "sdkconfig",
                    "esptool_py": "esptool", "esp-x32": "bin/xtensa-esp-elf-g++"}.get(label, label)
        if label not in ("esp32", "esp32-libs"):
            required += EXE
        if (target / ".verified").is_file() and (target / required).is_file():
            continue
        print(f"Downloading {label}…", flush=True)
        status("package", label=label, index=index, count=len(packages))
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=tools) as temp:
            archive = Path(temp) / "package"
            download(url, digest, archive)
            unpacked = Path(temp) / "unpacked"
            unpacked.mkdir()
            args = [required] if name == "bin" else ["--strip-components", "1"]
            subprocess.run([str(SYSTEM / ("tar" + EXE)), "-xf", archive, "-C", unpacked, *args], check=True)
            if not (unpacked / required).is_file():
                raise ValueError(f"Missing {label} in the downloaded package.")
            (unpacked / ".verified").touch()
            if target.exists():
                target.rename(Path(temp) / "incomplete")
            unpacked.rename(target)

    # Installed packages are auto-discovered. Empty local indexes keep CLI from
    # downloading unrelated cores, updating the tools or using a global sketchbook.
    for path in ("data", "user", "downloads", "cache"):
        (tools / path).mkdir(exist_ok=True)
    for name, key in (("package", "packages"), ("library", "libraries")):
        (tools / f"data/{name}_index.json").write_text(json.dumps({key: []}))
    config = tools / "arduino-cli.yaml"
    config.write_text(json.dumps({
        "directories": {key: str(tools / key) for key in ("data", "user", "downloads")},
        "build_cache": {"path": str(tools / "cache")},
        "updater": {"enable_notification": False},
    }))
    return tools / ("bin/arduino-cli" + EXE), config


# No AppleScript source is derived from a device name or other external string.
DIALOG = """
on run argv
    activate
    try
        set actionName to item 2 of argv
        set resultBox to display dialog (item 1 of argv) with title "AudOBD Touch" buttons {"Cancel", actionName} default button 1 cancel button 1 giving up after 180
        if gave up of resultBox then return "cancel"
        if button returned of resultBox is actionName then return "ok"
    on error number -128
        return "cancel"
    end try
end run
"""


def confirm(message, action, stage, **fields):
    if window is not None:
        return window.ask(stage, **fields)
    if WINDOWS:
        # Native Yes/No prompt, default No. No command text comes from the port.
        import ctypes
        box = ctypes.WinDLL("user32").MessageBoxW
        box.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_wchar_p, ctypes.c_uint]
        box.restype = ctypes.c_int
        flags = 0x04 | 0x100 | (0x30 if action == "Install" else 0x40)
        return box(None, message + "\n\n" + action + "?", "AudOBD Flasher", flags) == 6
    response = subprocess.run(["/usr/bin/osascript", "-e", DIALOG, message, action],
                              text=True, capture_output=True, check=True)
    return response.stdout.strip() == "ok"


def serial_ports(report):
    # Ignore network discoveries. Reject duplicate or malformed serial entries.
    ports = {}
    if not isinstance(report, dict) or report.get("error") or not isinstance(report.get("detected_ports"), list):
        raise ValueError("Cannot read the USB device list.")
    for entry in report["detected_ports"]:
        port = entry.get("port") if isinstance(entry, dict) else None
        if not isinstance(port, dict) or not port.get("protocol"):
            raise ValueError("Incomplete USB scan.")
        if port["protocol"] != "serial":
            continue
        address, props = port.get("address"), port.get("properties", {})
        if WINDOWS and isinstance(address, str):
            address = address.upper()
        if not isinstance(address, str) or address in ports or not isinstance(props, dict):
            raise ValueError("Ambiguous USB scan.")
        ports[address] = tuple(str(props.get(k, "")).lower() for k in ("vid", "pid", "serialNumber"))
    return ports


def find_display(before, after):
    added = after.keys() - before.keys()
    if len(added) != 1 or any(after.get(k) != v for k, v in before.items()):
        raise ValueError("Connect just one new display with a USB data cable.")
    port = added.pop()
    pattern = r"COM[1-9][0-9]{0,3}" if WINDOWS else r"/dev/cu\.[A-Za-z0-9_.-]+"
    if (not re.fullmatch(pattern, port) or after[port][:2] != BRIDGE or
            any(info[:2] == BRIDGE for info in before.values())):
        raise ValueError("Expected one CH340 USB adapter. Check the E32R28T marking and cable.")
    return port


def image_hashes(config):
    out = ROOT / "build/touch"
    names = ("audobd.ino.bin", "audobd.ino.bootloader.bin", "audobd.ino.partitions.bin", "boot_app0.bin")
    # The ESP32 upload recipe reads the boot selector from the platform directory.
    selector = config.parent / "data/packages/esp32/hardware/esp32/3.3.11/tools/partitions/boot_app0.bin"
    if (out / "boot_app0.bin").read_bytes() != selector.read_bytes():
        raise ValueError("The boot selector differs from this build.")
    return [hashlib.sha256((out / name).read_bytes()).digest() for name in names]


def guide(cli, env):
    def scan():
        result = subprocess.run([*cli, "board", "list", "--json"], cwd=ROOT, env=env,
                                check=True, capture_output=True, timeout=20)
        return serial_ports(json.loads(result.stdout))

    version = tomllib.loads((ROOT / "release.toml").read_text())["version"]
    hashes = image_hashes(cli[-1])
    before = scan()
    while any(info[:2] == BRIDGE for info in before.values()):
        if not confirm("Unplug the display and any other CH340 adapters first.", "Scan again", "unplug"):
            return
        before = scan()
    print("Choose No to stop without installing." if WINDOWS else
          "Follow the Mac prompts. Cancel leaves the display unchanged.", flush=True)
    if not confirm("Your build is ready. Check for ELEGOO E32R28T on a spare board. Connect it "
                   "directly to this computer with a USB data cable. Close other serial tools.", "Find display", "connect"):
        return
    after = scan()
    while after == before:
        if not confirm("No new display found. Try a different USB data cable or port.", "Try again", "retry"):
            return
        after = scan()
    port = find_display(before, after)
    if not confirm(f"Install AudOBD Touch {version} on {port}?\n\nConfirm this is your spare 4 MB "
                   "ELEGOO E32R28T. A USB adapter alone cannot identify the screen.\n\n"
                   "This replaces the existing software without a backup. Installation and recovery "
                   "are experimental. Keep USB connected until the upload finishes.", "Install",
                   "review", version=version, port=port):
        return
    if scan() != after or image_hashes(cli[-1]) != hashes:
        raise ValueError("The USB devices or build changed. Nothing was written.")
    print("Uploading. Keep the display connected and the computer awake…", flush=True)
    status("upload")
    try:
        subprocess.run([*cli, "upload", "--fqbn", FQBN, "--port", port, "--input-dir",
                        ROOT / "build/touch", "firmware/audobd"], cwd=ROOT, env=env, check=True)
    except (OSError, subprocess.CalledProcessError, KeyboardInterrupt):
        raise SystemExit("Upload interrupted. Keep the board on the bench. Read docs/recovery.md before retrying.")
    print("Upload complete. Wait for restart, then check the touchscreen in Simulation.")
    status("done")


def windows_build(cli, jobs):
    # Override the ESP32 core's custom partition copy just as build_touch.sh does.
    copy = r'cmd /d /c COPY /y "{build.source.path}\partitions_touch.csv" "{build.path}\partitions.csv"'
    return [*cli, "compile", "--jobs", jobs, "--fqbn", FQBN,
            "--build-path", ROOT / "build/touch", "--build-property",
            "compiler.cpp.extra_flags=-DAUDOBD_TOUCH=1 -DAUDOBD_MONITOR=1",
            "--build-property", "recipe.hooks.prebuild.3.pattern=" + copy, "firmware/audobd"]


def check_windows_build(config, env):
    out = ROOT / "build/touch"
    sketch = ROOT / "firmware/audobd"
    table = sketch / "partitions_touch.csv"
    if (out / "partitions.csv").read_bytes() != table.read_bytes():
        raise ValueError("The compiled layout differs from the Touch partition table.")
    rows = {r[0]: r for r in csv.reader(table.read_text().splitlines(), skipinitialspace=True)
            if r and not r[0].startswith("#")}
    limit = min(int(rows[s][4], 0) for s in ("app0", "app1"))
    firmware = (out / "audobd.ino.bin").read_bytes()
    stamp = (sketch / "release_stamp.h").read_text()
    source = re.search(r'#define AUDOBD_FIRMWARE_SOURCE "([^"]+)"', stamp)
    if not source or source[1].encode() not in firmware or not 0 < len(firmware) <= limit:
        raise ValueError("Wrong image size or source fingerprint.")
    for suffix in ("bootloader", "partitions"):
        if not (out / f"audobd.ino.{suffix}.bin").stat().st_size:
            raise ValueError(f"Empty {suffix} image.")
    subprocess.run([sys.executable, "-IB", "-X", "utf8", "tools/release_stamp.py", "--check"],
                   cwd=ROOT, env=env, check=True)
    image_hashes(config)
    print(f"Touch image {len(firmware):,} / {limit:,} bytes.")
    print("SHA-256", hashlib.sha256(firmware).hexdigest())


def lock_session(lock):
    if WINDOWS:
        import msvcrt
        lock.seek(0)
        msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        import fcntl
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)


def run():
    global window
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--build-only", action="store_true", help="Compile without USB discovery")
    modes.add_argument("--mac-app", "--windows-app", dest="desktop", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.desktop:
        if sys.stdin.isatty() or sys.stdout.isatty():
            raise SystemExit("Open AudOBD Flasher from the desktop app.")
        # Reserve the original output pipe for structured messages only. Build
        # tools, USB discovery and compiler logs cannot generate a GUI prompt.
        window = AppChannel(sys.stdin, os.fdopen(os.dup(1), "w", encoding="utf-8"))
        signal.signal(signal.SIGTERM, cancelled)
        os.dup2(2, 1)
        status("check")
    cache = (Path(os.environ["LOCALAPPDATA"]) / "AudOBD" if WINDOWS else
             Path.home() / "Library/Caches/AudOBDFlasher")
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / "session.lock").open("a+b") as lock:
        try:
            lock_session(lock)
        except OSError:
            status("busy")
            raise SystemExit("Another flasher is open. Finish that session first.")
        env = {k: v for k, v in os.environ.items() if not k.startswith(("ARDUINO_", "PYTHON"))}
        env["PYTHON_BIN"] = sys.executable
        env["BUILD_JOBS"] = str(min(4, os.cpu_count() or 1))
        env["PYTHONNOUSERSITE"] = "1"
        print("Checking the project files…", flush=True)
        subprocess.run([sys.executable, "-IB", "-X", "utf8", "tools/check.py"], cwd=ROOT, env=env, check=True)
        cli, config = prepare(cache, "win64" if WINDOWS else platform.machine())
        env.update(ARDUINO_CLI=str(cli), ARDUINO_CONFIG_FILE=str(config))
        print("Building AudOBD Touch. The first build can take several minutes…", flush=True)
        status("build")
        started = time.monotonic()
        command = [cli, "--config-file", config]
        build_cmd = windows_build(command, env["BUILD_JOBS"]) if WINDOWS else ["/bin/bash", "tools/build_touch.sh"]
        with subprocess.Popen(build_cmd, cwd=ROOT, env=env) as build:
            while build.poll() is None:
                try:
                    build.wait(timeout=30)
                except subprocess.TimeoutExpired:
                    seconds = int(time.monotonic() - started)
                    print(f"Still building… {seconds // 60}m {seconds % 60:02d}s", flush=True)
            if build.returncode:
                raise SystemExit("Build failed. The display is untouched. See docs/troubleshooting.md.")
        if WINDOWS:
            check_windows_build(config, env)
        print("Build complete. No display has been changed.", flush=True)
        if not args.build_only and (window is not None or sys.stdin.isatty()):
            status("scan")
            guide(command, env)


if __name__ == "__main__":
    try:
        run()
    except (EOFError, KeyboardInterrupt):
        sys.exit("\nStopped. If an upload was interrupted, read docs/recovery.md before retrying.")
    except SystemExit as error:
        if error.code:
            failure(error)
        raise
    except (OSError, subprocess.SubprocessError, ValueError) as error:
        failure(error)
        sys.exit(f"Setup stopped. {error}\nCheck your connection and disk space, then reopen the flasher. See docs/troubleshooting.md.")
