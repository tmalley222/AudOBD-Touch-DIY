# Verify a download

For USB installation, [get AudOBD Flasher for Windows and Mac](build.md). You can verify the download before connecting a display.

## Compare the checksum

Download **SHA256SUMS.txt** from the [same release](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/tag/flasher-2027-01-01) as the ZIP. In the folder containing your download, run the command for your system.

**Windows PowerShell**

```powershell
Get-FileHash .\AudOBD-Touch-Windows-x64.zip -Algorithm SHA256
```

**Mac Terminal**

```sh
shasum -a 256 AudOBD-Touch-Mac.zip
```

Compare all 64 digits with the line for your ZIP. Uppercase and lowercase letters are equivalent. If anything differs, stop and get a fresh copy from the original source.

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

## Package the downloads

From the same reviewed commit, run one command per platform.

```sh
python3 tools/check.py --history --windows-zip ../AudOBD-Touch-Windows-x64.zip
python3 tools/check.py --history --mac-zip ../AudOBD-Touch-Mac.zip
```

Each ZIP adds its own top-level launcher from the reviewed script in `tools/`. The Windows copy uses CRLF line endings. Both ZIPs exclude compiled firmware and downloaded tools. Extract each archive on its target operating system. Run `.\AudOBD-Flasher.cmd --build-only` in Windows PowerShell or `bash AudOBD-Flasher.command --build-only` on Mac. Verify the checks and image size before publishing the files and checksums.
