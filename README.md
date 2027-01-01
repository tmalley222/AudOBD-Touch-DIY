# AudOBD Touch

Live boost, RPM and temperatures on a 2.8-inch touchscreen for the **supercharged 2016 Audi A6 3.0T**. Arrange the gauges on screen, then use **Rewind** while parked to compare two moments from the last 15 seconds.

## Download AudOBD Flasher

| Download | Install |
| --- | --- |
| **[Windows 11 · x64](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/download/flasher-0.2.0/AudOBD-Flasher-Windows-x64.msi)** | Open the installer, choose **Install** and open AudOBD Flasher from Start. |
| **[Mac · macOS 14 or later](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/download/flasher-0.2.0/AudOBD-Flasher-Mac.dmg)** | Open the disk image, drag **AudOBD Flasher** to **Applications**, then open it there. |

The Mac app supports Intel and Apple silicon. Windows requires an Intel or AMD 64-bit PC. These builds have no verified publisher signature. macOS may block the app because it hasn’t been notarized. [Check your download](docs/release.md) if your computer warns you.

[Illustrated setup guide](https://audobd.pages.dev/setup#install) · [Installation details](docs/build.md) · [Parts and cost](docs/parts.md) · [Pair your OBDLink CX](docs/connect.md)

| Live gauges | Layout editor | 15-second Rewind |
| :---: | :---: | :---: |
| ![Six gauges showing RPM, boost, oil, coolant, charge air and voltage](docs/screens/cx-live.png) | ![Six dashboard positions ready to edit](docs/screens/grid-edit.png) | ![Temperature traces with a cursor for comparing two moments](docs/screens/temps-rewind.png) |

*Gauge screens shown with simulated readings.*

## Install with AudOBD Flasher

You'll need a spare **ELEGOO E32R28T** with 4 MB of flash, a USB-C **data** cable and an internet connection for the first build.

1. **Leave the display unplugged.** Open AudOBD Flasher and click **Start setup**. The app downloads the tools it needs and builds the software on your computer.
2. **Wait for Connect your display.** Plug in your spare display and click **Find display**. You can still cancel without changing the board.
3. **Check the model, port and version.** Installation replaces the software on the board **without a backup**. Only tick the box and click **Install** if you’re ready to replace it. Keep the cable connected until **Upload complete**.

After restart, [check the touchscreen](docs/assembly.md) before mounting it. If the install stops, follow the [USB recovery guide](docs/recovery.md).

[Already cloned the repo or want to build without USB?](docs/build.md#build-without-a-display)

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
