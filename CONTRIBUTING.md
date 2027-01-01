# Contributing to AudOBD Touch

Help with a confusing instruction, a reproducible bug or a missing test is welcome. For a security issue, [report it privately](SECURITY.md).

Only submit work you have the right to share. By submitting a patch, you offer your original contribution under the [same noncommercial license](LICENSING.md). Keep third-party notices intact and tell us where new artwork, data or text came from. Don't include vendor databases or real drive files.

## First contribution

1. Pick a single change. For a change to vehicle requests, pairing, recording or updates, discuss the behavior before writing code.
2. Start a branch from `main`. Describe the expected behavior and how to reproduce it with simulated data. Keep changes to a single behavior.
3. Run the relevant checks below. State which checks passed, what was simulated and which hardware steps remain. A successful build alone cannot verify wiring, Bluetooth or vehicle behavior.
4. Review the staged changes, then open a pull request. Check the name and email that will appear in your commits. Include a test and update the matching [guide](README.md) when the behavior changes.

## Where to work

| Area | Start here |
| --- | --- |
| Touch sketch, board pins and vehicle polling | [Sketch](firmware/audobd/audobd.ino), [hardware](firmware/audobd/hardware.h), [OBD](firmware/audobd/obd.cpp) |
| Touchscreen and CX setup | [Interface](firmware/audobd/touch_ui.cpp), [adapter picker](firmware/audobd/touch_adapter.inc), [host tests](tests/native) |
| Channel definitions and generated files | [Signal inputs](signals), [generator](tools/gen.py), [settings contract](tools/settings_contract.py) |
| Installer windows | [Mac app](tools/mac/Flasher.swift), [Windows app](tools/windows/Flasher.cs), [packaging](docs/release.md) |
| USB installation | [Windows launcher](tools/flash_windows.cmd), [Mac launcher](tools/flash_mac.sh), [USB setup](tools/flasher.py), [Flasher tests](tests/test_flasher.py) |
| Desktop and offline analysis | [Suite](suite/README.md), [Rust engine](suite/engine/src), [Mac UI](suite/macOS/Sources/Flasher) |
| Separate card prototype | [Bench guide](experiments/card/README.md) |

## Checks from a fresh checkout

Open a terminal in the project root. Use [the build prerequisites](docs/build.md) with Python 3.11 or later. The native display tests use Clang. The separate Mac Suite tests also use Swift and Rust. These checks do not flash hardware.

```sh
python3 tools/check.py
python3 -m unittest discover -v
```

The first command checks generated files, the signal catalogue, flash partitions, Markdown links and illustrations. Unittest runs Python and native display checks. Read the summary for skipped platform tests.

For a firmware change run `bash tools/build_touch.sh`. For desktop changes install the [Suite prerequisites](docs/suite.md) and run `bash tools/test_suite.sh`. The Suite checks also import synthetic card recordings, including one with missing frames. For the optional card build follow its separate [checks](experiments/card/README.md).

When changing definitions or fingerprinted source files, regenerate in this order and inspect the diff. Changing the catalogue can break recorded files. Review the desktop reader and backward compatibility before changing a catalogue identifier.

```sh
python3 tools/gen.py
python3 tools/settings_contract.py
python3 tools/release_stamp.py
python3 tools/check.py
```

## Before sharing

Keep mobile sources, widgets and project files out of this checkout and its history. Stage specific files and review every addition. Keep personal signing changes, asset catalogs containing private art, device settings, real drives, screenshots with identifiers and build outputs out of Git. Use synthetic fixtures. See the [privacy checklist](PRIVACY.md).

```sh
git status --short
git diff --cached --check
git diff --cached --stat
python3 tools/check.py --history
python3 tools/check.py --index
```

The index check reads every staged file, checks for common private values and expects staged files to match the working copy. The history check scans file contents across all local branches and tags in a full clone. Review commit messages, author details and screenshots separately. Never attach whole logs or report private information in a pull request.

Keep this release focused on the tested A6. Use simulated data for changes to vehicle requests. Leave the companion service disabled in standalone builds. Run `python3 -m unittest tests.test_flasher` to test Flasher with simulated USB ports. Use the virtual gauge for AudOBD Suite tests.

## What reviewers check

Check that the test reproduces the problem before the fix. Review the changes to data storage, permissions and pairing. Run the [release checks](docs/release.md) before packaging. Never give a pull request access to signing keys, a real vehicle or an attached display.
