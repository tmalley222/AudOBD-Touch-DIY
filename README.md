# AudOBD Touch

A DIY touchscreen gauge for the **supercharged 2016 Audi A6 3.0T**. See boost, RPM and oil temperature at a glance. Choose the readings on each page, then use **Rewind** to compare the last 15 seconds while parked.

[**Get the Mac flasher**](https://audobd.pages.dev/setup#install) · [Try sample drives](docs/suite.md) · [Parts and cost](docs/parts.md) · [Build your gauge](docs/build.md) · [Pair the OBDLink CX](docs/connect.md) · [PolyForm Noncommercial 1.0.0](LICENSE)

> **DIY source preview.** Start with the Mac demo or bench simulation. We've tested one A6. First pairing and reconnection with the new touchscreen controls have only been tested in simulation. Physical installation and recovery still need verification on a spare board.

| Drive | Edit your layout | Rewind |
| :---: | :---: | :---: |
| ![Drive dashboard showing six live gauges](docs/screens/cx-live.png) | ![Touchscreen editor with six replaceable readings](docs/screens/grid-edit.png) | ![Temperature history with a movable time cursor](docs/screens/temps-rewind.png) |

*Screens from the gauge firmware using simulated readings.*

## What you need

The **OBDLink CX** plugs into the car’s diagnostic port. The **ELEGOO E32R28T** display connects to it over Bluetooth and takes power over USB-C. Pair the adapter and set up your dashboard directly on the touchscreen. **No phone is required.** This build leaves the phone service off. Firmware updates use USB.

| Part | What to look for |
| --- | --- |
| Display | ELEGOO E32R28T with a 2.8-inch resistive touchscreen, purchased separately |
| Adapter | OBDLink CX |
| Power and mounting | USB data cable, regulated 5 V USB power, insulating case and secure mount |
| Installation | Mac running macOS 14 or later and internet for the first build |

The [example parts budget](docs/parts.md) is **$68 with a CX you already own** or **$148 with a new CX**. Both estimates include the full display two-pack, power, DIY mounting, tax and shipping. You can use your own case and mount.

## Start on your Mac

Download the [Mac ZIP](https://audobd.pages.dev/setup#install), extract the whole folder and double-click **AudOBD-Flasher.command** with the display unplugged. Terminal shows progress as Flasher sets up its own tools and builds the firmware. Choose **Cancel** to finish without writing to a display.

Already downloaded this repository from GitHub? Open Terminal in the project folder and run this command.

```sh
bash tools/flash_mac.sh
```

## From the workbench to the car

1. [Check the parts](docs/parts.md). Match the board marking and adapter before ordering.
2. [Build and install over USB](docs/build.md). When prompted, connect one spare E32R28T and choose **Find display**. **Install** replaces the board software without a backup.
3. [Test the screen and fit the case](docs/assembly.md). Run **Simulation** on the bench to check the gauges, tabs and touch controls.
4. [Pair the CX](docs/connect.md). With the car parked, select **Car adapter → Find adapters**, confirm your CX and check that the car is sending readings.
5. [Set up your dashboard](docs/layouts.md). Try a six-reading grid, change units and compare two points in **Rewind**.

**Test vehicle** · 2016 Audi A6 3.0T, supercharged, eight-speed automatic. Other vehicle configurations are untested. Make changes while parked and use the car’s instruments and warnings for driving decisions.

## Explore a drive

[AudOBD Suite for Mac](docs/suite.md) includes two generated drives. Compare them at 90 seconds to see how the same graph looks with and without a five-second gap. You can try this without buying hardware. Suite also includes a virtual gauge for practicing setup.

[Rewind](docs/recording.md) keeps recent readings in memory. The [microSD recording prototype](experiments/card/README.md) is a separate build for bench testing.

## Learn how it works

Follow an engine speed reading from its [signal definition](signals/obd01.toml) through the [generator](tools/gen.py), [vehicle requests](firmware/audobd/obd.cpp) and [display code](firmware/audobd/touch_monitor.inc). The catalogue includes experimental readings. A **likely** label means the reading’s identity still needs confirmation.

If you learn something useful, [share a test or improve a guide](CONTRIBUTING.md). Use simulated readings so your vehicle and trips stay private.

## License and support

AudOBD Touch is **free for noncommercial use** under the [PolyForm Noncommercial License 1.0.0](LICENSE). Build your own, modify it and share what you learn. See [using and sharing AudOBD](LICENSING.md) for required notices and commercial permissions.

[Updates and recovery](docs/recovery.md) · [Troubleshooting](docs/troubleshooting.md) · [Get help](SUPPORT.md) · [Contribute](CONTRIBUTING.md) · [Privacy](PRIVACY.md) · [Report a security issue](SECURITY.md)
