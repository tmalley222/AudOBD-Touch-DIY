"""Prepare a private Mac toolchain, build the DIY firmware, optionally upload it."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile
import time
import tomllib

ROOT = Path(__file__).resolve().parents[1]
PINS = ROOT / "tools/flasher.toml"
FQBN = "esp32:esp32:esp32:PartitionScheme=custom"
BRIDGE = ("0x1a86", "0x7523")


def download(url, expected, archive):
    subprocess.run(["/usr/bin/curl", "-q", "--proto", "=https", "--proto-redir", "=https",
                    "-fL", "--retry", "3", "--connect-timeout", "20", "--max-time", "1800",
                    "-#", "-o", archive, url], check=True)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != expected:
            raise SystemExit("A download failed verification. Reopen the flasher to retry.")


def prepare(cache, arch):
    # Cache only completed extractions, never a partial download. An interrupted
    # first launch reuses all packages already verified for this manifest.
    manifest = PINS.read_bytes()
    tools = cache / (arch + "-" + hashlib.sha256(manifest).hexdigest()[:16])
    for name, pins in tomllib.loads(manifest.decode()).items():
        url, digest = pins.get("both") or pins[arch]
        target = tools / name
        label = "Arduino CLI" if name == "bin" else target.parent.name
        required = {"Arduino CLI": "arduino-cli", "esp32": "platform.txt", "esp32-libs": "sdkconfig",
                    "esptool_py": "esptool", "esp-x32": "bin/xtensa-esp-elf-g++"}.get(label, label)
        if (target / ".verified").is_file() and (target / required).is_file():
            continue
        print(f"Downloading {label}…", flush=True)
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=tools) as temp:
            archive = Path(temp) / "package"
            download(url, digest, archive)
            unpacked = Path(temp) / "unpacked"
            unpacked.mkdir()
            args = ["arduino-cli"] if name == "bin" else ["--strip-components", "1"]
            subprocess.run(["/usr/bin/tar", "-xf", archive, "-C", unpacked, *args], check=True)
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
    return tools / "bin/arduino-cli", config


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


def confirm(message, action):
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
        if not isinstance(address, str) or address in ports or not isinstance(props, dict):
            raise ValueError("Ambiguous USB scan.")
        ports[address] = tuple(str(props.get(k, "")).lower() for k in ("vid", "pid", "serialNumber"))
    return ports


def find_display(before, after):
    added = after.keys() - before.keys()
    if len(added) != 1 or any(after.get(k) != v for k, v in before.items()):
        raise ValueError("Connect just one new display with a USB data cable.")
    port = added.pop()
    if (not re.fullmatch(r"/dev/cu\.[A-Za-z0-9_.-]+", port) or after[port][:2] != BRIDGE or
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
        if not confirm("Unplug the display and any other CH340 adapters first.", "Scan again"):
            return
        before = scan()
    print("Follow the Mac prompts. Cancel leaves the display unchanged.", flush=True)
    if not confirm("Your build is ready. Check for ELEGOO E32R28T on a spare board. Connect it "
                   "directly to this Mac with a USB data cable. Close other serial tools.", "Find display"):
        return
    after = scan()
    while after == before:
        if not confirm("No new display found. Try a different USB data cable or port.", "Try again"):
            return
        after = scan()
    port = find_display(before, after)
    if not confirm(f"Install AudOBD Touch {version} on {port}?\n\nConfirm this is your spare 4 MB "
                   "ELEGOO E32R28T. A USB adapter alone cannot identify the screen.\n\n"
                   "This replaces the existing software without a backup. Installation and recovery "
                   "are experimental. Keep USB connected until the upload finishes.", "Install"):
        return
    if scan() != after or image_hashes(cli[-1]) != hashes:
        raise ValueError("The USB devices or build changed. Nothing was written.")
    print("Uploading. Keep the display connected and the Mac awake…", flush=True)
    try:
        subprocess.run([*cli, "upload", "--fqbn", FQBN, "--port", port, "--input-dir",
                        ROOT / "build/touch", "firmware/audobd"], cwd=ROOT, env=env, check=True)
    except (OSError, subprocess.CalledProcessError, KeyboardInterrupt):
        raise SystemExit("Upload interrupted. Keep the board on the bench. Read docs/recovery.md before retrying.")
    print("Upload complete. Wait for restart, then check the touchscreen in Simulation.")


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-only", action="store_true", help="Compile without USB discovery")
    args = parser.parse_args()
    cache = Path.home() / "Library/Caches/AudOBDFlasher"
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / "session.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise SystemExit("Another flasher is open. Finish that session first.")
        env = {k: v for k, v in os.environ.items() if not k.startswith(("ARDUINO_", "PYTHON"))}
        env["PYTHON_BIN"] = sys.executable
        env["BUILD_JOBS"] = str(min(4, os.cpu_count() or 1))
        env["PYTHONNOUSERSITE"] = "1"
        print("Checking the project files…", flush=True)
        subprocess.run([sys.executable, "-B", "tools/check.py"], cwd=ROOT, env=env, check=True)
        cli, config = prepare(cache, platform.machine())
        env.update(ARDUINO_CLI=str(cli), ARDUINO_CONFIG_FILE=str(config))
        print("Building AudOBD Touch. The first build can take several minutes…", flush=True)
        started = time.monotonic()
        with subprocess.Popen(["/bin/bash", "tools/build_touch.sh"], cwd=ROOT, env=env) as build:
            while build.poll() is None:
                try:
                    build.wait(timeout=30)
                except subprocess.TimeoutExpired:
                    seconds = int(time.monotonic() - started)
                    print(f"Still building… {seconds // 60}m {seconds % 60:02d}s", flush=True)
            if build.returncode:
                raise SystemExit("Build failed. The display is untouched. See docs/troubleshooting.md.")
        print("Build complete. No display has been changed.", flush=True)
        if not args.build_only and sys.stdin.isatty():
            guide([cli, "--config-file", config], env)


if __name__ == "__main__":
    try:
        run()
    except (EOFError, KeyboardInterrupt):
        sys.exit("\nStopped. If an upload was interrupted, read docs/recovery.md before retrying.")
    except (OSError, subprocess.SubprocessError, ValueError) as error:
        sys.exit(f"Setup stopped. {error}\nCheck your connection and disk space, then reopen the flasher. See docs/troubleshooting.md.")
