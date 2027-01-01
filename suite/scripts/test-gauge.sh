#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
c++ -std=c++17 -Wall -Wextra -Werror gauge/format_test.cpp -o build/test-gauge
c++ -std=c++17 -Wall -Wextra -Werror -Igauge ../experiments/card/test_card.cpp -o build/test-card
python3 - <<'PY'
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import subprocess


def review(raw):
    with TemporaryDirectory() as temp:
        card = Path(temp) / "drive.aod"
        card.write_bytes(raw)

        def call(op, **args):
            line = json.dumps(dict(op=op, **args)) + "\n"
            result = subprocess.run(["build/engine-host", "--suite", str(Path(temp) / "Drives")],
                                    input=line, capture_output=True, text=True, check=True)
            return json.loads(result.stdout)

        result = call("import", path=str(card))
        assert result["imported"] == 1 and call("import", path=str(card))["imported"] == 0
        return call("review", key=result["key"])["drive"]["meta"]


raw = subprocess.check_output(["build/test-gauge"])
for lost in (False, True):
    meta = review(raw[:-23] if lost else raw)
    assert meta["incomplete"] == lost and meta["number"] == 73
    assert meta["frames"] == 9-int(lost) and meta["duration"] == 800-100*int(lost)
    assert meta["peaks"] == [908-int(lost), 65.0, 50.0, 98.0, 165.0]
    print("C++ card → Rust library → offline replay", meta["frames"], "frames", "recovered" if lost else "complete")

prototype = review(subprocess.check_output(["build/test-card"]))
assert prototype["frames"] == 450 and prototype["duration"] == 44900
assert prototype["incomplete"] and prototype["lost"] == 3
print("Experimental recorder → Rust library → offline replay, 450 frames, 3 losses reported")
PY
