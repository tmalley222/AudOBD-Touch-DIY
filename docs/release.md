# Verify a download

For USB installation, [get AudOBD Flasher for Windows and Mac](build.md). You can verify the download before connecting a display.

## Before opening

The Mac disk image contains a locally signed app with no Apple Developer ID or notarization. The Windows installer has no Authenticode signature. Either system may block the first launch. Keep system protections on. If you see a warning, check the source and the file. See [Apple’s guidance](https://support.apple.com/en-us/102445). If you are unsure, stop. The checksum helps identify the release file and does not establish publisher identity.

## Compare the checksum

Download **SHA256SUMS.txt** from the [same release](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/tag/flasher-0.2.0) as the installer. In the folder containing your download, run the command for your system.

**Windows PowerShell**

```powershell
Get-FileHash .\AudOBD-Flasher-Windows-x64.msi -Algorithm SHA256
```

**Mac Terminal**

```sh
shasum -a 256 AudOBD-Flasher-Mac.dmg
```

Compare all 64 digits with the line for your installer. Uppercase and lowercase letters are equivalent. If anything differs, stop and get a fresh copy from the original source.

## Check the project files

For development, extract the GitHub source ZIP and open the folder that contains `README.md`. With [Python 3.11 or newer](build.md), run the source checks.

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

## Build the single Mac app

For a local build use macOS, a recent Xcode with Swift and both Mac targets, Python 3.11 or newer and a reviewed Git index. Run these commands in the project root. The window tests use a temporary mock installer.

```sh
python3 -B -m unittest tests.test_flasher tests.test_source_release
testdir=$(mktemp -d)
xcrun swiftc -parse-as-library tools/mac/Session.swift tests/mac/WindowTests.swift -o "$testdir/windows"
"$testdir/windows"
python3 -B tools/build_mac_app.py ../MacPreview
```

The builder accepts a new output directory. It verifies the public source, compiles a universal SwiftUI app and bundles a checked source archive. It draws the gauge icon locally and verifies the display rendering from the AudOBD site. Use `--artwork /path/to/fit.webp` to supply the same file offline. The resulting ZIP expands to **AudOBD Flasher.app** alone. The builder verifies its signature, both architectures and the executable permission after extraction.

The default ad hoc signature is for local testing. Before public distribution use `--identity` with the full Developer ID Application identity, review the identity for public disclosure and follow [Apple’s notarization guide](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution). Staple and validate the accepted ticket, repackage the stapled app, refresh the checksum and retest that exact download on clean Intel and Apple silicon Macs. Keep signing credentials outside the checkout. Check the USB and recovery instructions on a spare board before promoting a release.

To create the disk image with the app and Applications shortcut, install `dmgbuild==2.0.0` in your build environment and run the command below. Verify the read-only volume and the app again after copying it off the volume.

```sh
python3 -B tools/build_dmg.py "../MacPreview/AudOBD Flasher.app" ../AudOBD-Flasher-Mac.dmg
```

## Build the Windows installer

From the same reviewed checkout on the build Mac, save the [display rendering](https://audobd.pages.dev/media/fit.webp) as `../fit.webp`. Run `python3 -B tools/windows/prepare.py ../WindowsBuild ../fit.webp`. This checks the image, exports the reviewed files, packages the gauge icon and prepares the license text. The source archive must match the Mac app’s embedded `Touch.zip`.

Copy the resulting folder to Windows 11 x64. Extract [WiX 3.14.1 binaries](https://github.com/wixtoolset/wix3/releases/tag/wix3141rtm) into its `wix` subfolder. From that folder’s parent run `build.cmd`. The .NET Framework compiler produces the windowed application. Windows Installer installs it for the current account and adds a Start shortcut. Test the MSI and its uninstall path. Use Authenticode signing and timestamping when publisher credentials are available. Record the checksum of the final MSI.

## Package optional command launchers

From the same reviewed commit, run one command per platform.

```sh
python3 tools/check.py --history --windows-zip ../AudOBD-Touch-Windows-x64.zip
python3 tools/check.py --history --mac-zip ../AudOBD-Touch-Mac.zip
```

Each ZIP adds its own top-level launcher from the reviewed script in `tools/`. The Windows copy uses CRLF line endings. Both ZIPs exclude compiled firmware and downloaded tools. Extract each archive on its target operating system. Run `.\AudOBD-Flasher.cmd --build-only` in Windows PowerShell or `bash AudOBD-Flasher.command --build-only` on Mac. Verify the checks and image size before publishing the files and checksums.
