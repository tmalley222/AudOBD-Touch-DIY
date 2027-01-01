#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
py="${PYTHON_BIN:-python3}"
"$py" experiments/card/prepare.py
out=build/card-host
src=build/card-sketch/audobd
mkdir -p "$out"
host=(clang++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all)
"${host[@]}" -Wall -Wextra -Werror -Isuite/gauge experiments/card/test_card.cpp -o "$out/test_card"
"$out/test_card" > "$out/sample.aod"
echo "Card framing and write failure tests passed"
"${host[@]}" -DAUDOBD_TOUCH=1 -DAUDOBD_MONITOR=1 -Itests/native/nav_stubs -Itests/native -I"$src" \
  experiments/card/test_card_ui.cpp tests/native/monitor_bounds.cpp "$src/touch_data.cpp" -o "$out/test_card_ui"
"$out/test_card_ui"
