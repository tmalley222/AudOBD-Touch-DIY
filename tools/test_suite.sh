#!/bin/bash
# Local simulation checks. No signing, real ports, backups or car data.
set -euo pipefail
cd "$(dirname "$0")/../suite"
mkdir -p build
python3 scripts/examples.py
cargo test --locked -j 2
cargo build --locked -j 2
cp target/debug/audobd-engine build/engine-host
cc -std=c11 -Wall -Wextra -Werror probe/test_touch.c -o build/test-touch
build/test-touch
mkdir -p build/probe-stubs/soc
for name in io_mux_reg gpio_reg rtc_io_reg gpio_sig_map; do
    touch "build/probe-stubs/soc/$name.h"
done
cc -std=c11 -O2 -Wall -Werror -Ibuild/probe-stubs probe/test_wiring.c -o build/test-wiring
build/test-wiring
bash scripts/test-gauge.sh
swift test --package-path macOS -j 2
