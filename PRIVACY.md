# Keep car and drive data private

Use the [synthetic demo](docs/suite.md) for examples and bug reports. No real drives, phone data, adapter addresses, keys, VINs or routes belong in the repository.

| Location | What can be there | What you can do |
| --- | --- | --- |
| Touch | Chosen adapter address, Bluetooth bonds, settings, crash information and temporary history | Review the **Connection** screen privately. Power cycling keeps the saved settings and bonds. The DIY firmware leaves the phone service off. |
| Mac | Suite’s local library and copies of imported files, including original journals | Protect your macOS account and storage. Suite does not encrypt the library itself. Never import a private file merely to report a bug. |
| Experimental card | Vehicle readings, sequence and timing data in local recordings | Keep the card and reader physically secure. The files are unencrypted. |

Recordings imported from other devices can contain timestamps, vehicle identifiers and GPS routes. Review files, backups and synced copies before sharing anything.

AudOBD Flasher downloads build tools from GitHub and Arduino over HTTPS. It builds locally and checks the available serial ports on your computer during guided setup. It does not send the port list or firmware to a server. Keep command output and local build files private. Both can contain your account name or file paths. The [setup guide](docs/build.md) explains how to remove the cached downloads.

## Before sharing a report

1. Reproduce with synthetic values if possible. Describe the symptom in text.
2. Remove device names, serial numbers, VIN, registration, adapter addresses, account identifiers, dates, locations and recognizable landmarks. Inspect every screen edge.
3. Never attach a raw log, journal, phone backup, screenshot of a route, device dump, complete drive folder, crash archive, card file or signing file. Even a speed trace with timestamps may identify a trip.
4. If personal data has already been shared, stop distributing it and use the [private reporting procedure](SECURITY.md). Do not paste it a second time.

Installing another build can leave settings, old phone approvals or Bluetooth data on the board. Before giving it away, verify that you have cleared its storage.
