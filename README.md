# AudOBD Touch

Live boost, RPM and temperatures on a 2.8-inch touchscreen for the **supercharged 2016 Audi A6 3.0T**. Arrange the gauges on screen, then use **Rewind** while parked to compare two moments from the last 15 seconds.

## [↓ Download AudOBD Flasher for Mac](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/download/flasher-mac-2027-01-01/AudOBD-Touch-Mac.zip)

macOS 14 or later · [Installation guide](docs/build.md) · [Parts and cost](docs/parts.md) · [Pair your OBDLink CX](docs/connect.md)

| Live gauges | Layout editor | 15-second Rewind |
| :---: | :---: | :---: |
| ![Six gauges showing RPM, boost, oil, coolant, charge air and voltage](docs/screens/cx-live.png) | ![Six dashboard positions ready to edit](docs/screens/grid-edit.png) | ![Temperature traces with a cursor for comparing two moments](docs/screens/temps-rewind.png) |

*Gauge screens shown with simulated readings.*

## Install with AudOBD Flasher

You'll need a spare **ELEGOO E32R28T** display with 4 MB of flash, a USB-C **data** cable and an internet connection. Flasher sets up the tools and builds the firmware on your Mac.

1. **Leave the display unplugged.** Unzip `AudOBD-Touch-Mac.zip` in Finder. Open the extracted folder and double-click **AudOBD-Flasher.command**.
2. Wait for **Build complete** in Terminal. The first run downloads about 550 MB of tools. You can choose **Cancel** here to stop without changing a display.
3. **Connect the display when prompted.** Choose **Find display**. Check the board marking, port and firmware version.
4. Choose **Install** only if you can replace the software on that board. **Flasher makes no backup.** Keep the cable connected and your Mac awake until you see **Upload complete**.

After restart, [check the touchscreen](docs/assembly.md) before mounting it. If the install stops, follow the [USB recovery guide](docs/recovery.md).

Already cloned the repo? Run `bash tools/flash_mac.sh` from the project folder to open the same installer.

## Connect to your A6

The **OBDLink CX** plugs into the car's diagnostic port. The display uses USB power and connects to the CX over Bluetooth. **No phone is required.**

1. With the car parked, open **Car adapter → Find adapters** on the display. [Confirm your CX](docs/connect.md) and check that the car is sending data.
2. [Choose your gauges and units](docs/layouts.md). Try boost and RPM together, or put oil, coolant and charge air temperatures on one page.
3. [Use Rewind](docs/recording.md) to compare readings while parked. The gauge keeps the last 15 seconds in memory.

### Compatibility

We’ve tested one supercharged 2016 A6 3.0T with the eight-speed automatic. Other configurations are unverified. USB installation, recovery and the new touchscreen pairing flow still need physical testing. Use the vehicle's instruments and warnings for driving decisions.

## Explore the software

- [AudOBD Suite for Mac](docs/suite.md) lets you compare two sample drives without a car. Its virtual gauge is separate from Flasher.
- [Follow an RPM reading](signals/obd01.toml) from the [vehicle requests](firmware/audobd/obd.cpp) to the [display](firmware/audobd/touch_monitor.inc). Readings marked **likely** still need confirmation.
- [Explore microSD recording](experiments/card/README.md) in a separate experimental build.

AudOBD Touch is **free for noncommercial use** under the [PolyForm Noncommercial License 1.0.0](LICENSE). [Sharing and commercial permissions](LICENSING.md) · [Contribute](CONTRIBUTING.md)

[Troubleshooting](docs/troubleshooting.md) · [Support](SUPPORT.md) · [Privacy](PRIVACY.md) · [Report a security issue](SECURITY.md)
