# AudOBD Suite

[Build the Mac app and try the two example drives](../docs/suite.md). Suite handles offline review and simulations. For USB installation, use [AudOBD Flasher](../docs/build.md).

- [engine/src/suite](engine/src/suite) reads recordings, manages local copies, runs a virtual gauge and handles the desktop protocol.
- [macOS](macOS) contains the SwiftUI desktop app and tests. [scripts/examples.py](scripts/examples.py) creates the two synthetic inputs required by Cargo.
- [engine/src/lib.rs](engine/src/lib.rs) contains the installer state machine. The source build returns an empty port list and rejects real board checks. The [package check](engine/src/release.rs) always rejects physical installations. Only the in-memory simulator uses the example bytes.
- [probe](probe) holds reference display probe source and host checks. [gauge](gauge) holds the card format shared with the [experimental logger](../experiments/card/README.md).

No precompiled helper, board flash image, app archive or physical backup is included. Run the [development checks](../CONTRIBUTING.md) from the root.
