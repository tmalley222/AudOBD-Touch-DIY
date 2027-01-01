#!/bin/bash
# Compile the E32R28T monitor with optional phone support. Never opens a serial port.
set -euo pipefail
cd "$(dirname "$0")/.."
py=${PYTHON_BIN:-python3}
"$py" -c 'import tomllib' || { echo 'Set PYTHON_BIN to Python 3.11 or newer.' >&2; exit 2; }
"$py" tools/gen.py --check
"$py" tools/settings_contract.py --check
"$py" tools/release_stamp.py --check
cli=("${ARDUINO_CLI:-arduino-cli}")
if [[ -n "${ARDUINO_CONFIG_FILE:-}" ]]; then cli+=(--config-file "$ARDUINO_CONFIG_FILE"); fi
out="$PWD/build/touch"
table="$PWD/firmware/audobd/partitions_touch.csv"
mkdir -p "$out"
"${cli[@]}" compile --jobs "${BUILD_JOBS:-1}" \
  --fqbn esp32:esp32:esp32:PartitionScheme=custom --build-path "$out" \
  --build-property "compiler.cpp.extra_flags=-DAUDOBD_TOUCH=1 -DAUDOBD_MONITOR=1" \
  --build-property "recipe.hooks.prebuild.3.pattern=/bin/cp -f \"$table\" \"{build.path}/partitions.csv\"" \
  firmware/audobd
cmp "$table" "$out/partitions.csv"
"$py" tools/release_stamp.py --check
"$py" - "$out" "$table" <<'PY'
from pathlib import Path
import csv, hashlib, re, sys
out = Path(sys.argv[1])
rows = {r[0]:r for r in csv.reader(Path(sys.argv[2]).read_text().splitlines(),skipinitialspace=True)
        if r and not r[0].startswith("#")}
limit = min(int(rows[s][4],0) for s in ("app0","app1"))
firmware = (out/"audobd.ino.bin").read_bytes()
stamp = Path("firmware/audobd/release_stamp.h").read_text()
source = re.search(r'#define AUDOBD_FIRMWARE_SOURCE "([^"]+)"',stamp).group(1)
if not 0 < len(firmware) <= limit or source.encode() not in firmware:
    sys.exit("Wrong image size or source fingerprint")
for suffix in ("bootloader","partitions"):
    if not (out/f"audobd.ino.{suffix}.bin").stat().st_size:
        sys.exit(f"Missing {suffix}")
print(f"Touch image {len(firmware):,} / {limit:,} bytes. Free {limit-len(firmware):,} bytes.")
print("SHA-256",hashlib.sha256(firmware).hexdigest())
PY
