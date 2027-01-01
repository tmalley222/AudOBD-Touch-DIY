# Verify a download

For USB installation, [get AudOBD Flasher for Mac](build.md). You can verify the download before connecting a display.

## Compare the checksum

If your download includes a checksum file, keep both files in the same folder. Open Terminal in that folder and run the verification command before unpacking.

```sh
shasum -a 256 -c SHA256SUMS.txt
```

For the Mac installer, look for `AudOBD-Touch-Mac.zip: OK`. A developer archive may be named `AudOBD-Touch-source.zip`. If the checksum differs, stop and obtain a fresh copy from the original source. Compare against a checksum you trust.

## Check the project files

For development, extract the ZIP and open the folder that contains `README.md`. With [Python 3.11 or newer](build.md), run the source checks.

```sh
python3 tools/check.py
```

This verifies the generated catalogue and settings, partition layout, source fingerprint, license texts and local documentation links. Continue to [USB installation](build.md) or [try the Mac examples](suite.md).

## Build a source archive

Start in a full clone with a clean working tree. Review commit messages, author details, branches, tags, screenshots and [notices](../LICENSING.md). Run the [tests for your changes](../CONTRIBUTING.md). The following commands check the working tree, scan previous file versions for private information and assemble the archive from Git’s index. Check the resulting archive separately before sharing it.

```sh
git status --short
git diff --cached --check
python3 tools/check.py --history --index
python3 tools/check.py --source-zip ../AudOBD-Touch-source.zip
```

Stop on unexpected changes or a failed check. The packaging command verifies a fresh source copy, compares each ZIP entry with the index and prints a SHA-256 checksum. Choose a new name if a ZIP already exists.

Extract the finished archive into a separate directory. Repeat the [firmware build](build.md) and compare the embedded source fingerprint and application size. Use the [bench checklist](assembly.md) and [pairing guide](connect.md) for hardware checks.

## Package the Mac download

Run `python3 tools/check.py --history --mac-zip ../AudOBD-Touch-Mac.zip` from the checked source. This adds an executable copy of `tools/flash_mac.sh` named `AudOBD-Flasher.command` in the top folder. The ZIP contains no compiled firmware or downloaded tools. Extract it with Finder and run `bash AudOBD-Flasher.command --build-only` from the extracted folder. Verify the checks and image size before updating the download and checksum on the site.
