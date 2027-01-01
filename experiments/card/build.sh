#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
py="${PYTHON_BIN:-python3}"
"$py" tools/gen.py --check
"$py" tools/settings_contract.py --check
"$py" tools/release_stamp.py --check
"$py" experiments/card/prepare.py
cli=("${ARDUINO_CLI:-arduino-cli}")
if [[ -n "${ARDUINO_CONFIG_FILE:-}" ]]; then cli+=(--config-file "$ARDUINO_CONFIG_FILE"); fi
sketch="$PWD/build/card-sketch/audobd"
table="$sketch/partitions_touch.csv"
out="$PWD/build/card-firmware"
mkdir -p "$out"
"${cli[@]}" compile --jobs 1 --fqbn esp32:esp32:esp32:PartitionScheme=custom --build-path "$out" \
  --build-property "compiler.cpp.extra_flags=-DAUDOBD_TOUCH=1 -DAUDOBD_MONITOR=1" \
  --build-property "recipe.hooks.prebuild.3.pattern=/bin/cp -f \"$table\" \"{build.path}/partitions.csv\"" \
  "$sketch"
cmp "$table" "$out/partitions.csv"
"$py" - "$sketch" "$out" <<'PY'
import csv, re, sys
from pathlib import Path
sketch, out = map(Path,sys.argv[1:])
rows = csv.reader((sketch/'partitions_touch.csv').read_text().splitlines())
slots = {r[0]: int(r[4],0) for r in rows if r and r[0] in {'app0','app1'}}
limit = min(slots['app0'],slots['app1'])
data = (out/'audobd.ino.bin').read_bytes()
source = re.search(r'AUDOBD_FIRMWARE_SOURCE "([^"]+)"', (sketch/'release_stamp.h').read_text()).group(1)
if not 0 < len(data) <= limit or source.encode() not in data or b'experimental-card' not in data:
    raise SystemExit('Unexpected microSD image size or source')
print(f'Experimental microSD firmware {len(data):,} / {limit:,} bytes. No upload performed.')
PY
