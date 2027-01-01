# Buy the right parts

[Start here](../README.md) · **1 Parts** → [2 Install](build.md) → [3 Assembly](assembly.md) → [4 Connect](connect.md)

**Test vehicle** · Supercharged 2016 Audi A6 3.0T with the eight-speed automatic. The gauge uses engine and transmission requests specific to this car. Even another A6 can have different controllers or software. Other vehicles, adapters and display revisions are untested. To explore the software without connecting to a car, try the [desktop examples](suite.md).

## Shopping list

| Qty | Look for | Check before paying |
| --- | --- | --- |
| 1 | **ELEGOO E32R28T** integrated ESP32 and 2.8-inch resistive touchscreen, sourced separately | ESP32-WROOM-32E, ILI9341, 240 × 320 pixels, 4 MB flash, USB-C. Firmware uses landscape 320 × 240. Confirm the model code, even if the listing includes two. |
| 1 | **OBDLink CX** Bluetooth Low Energy adapter | Reuse a CX you already have. MX+, LX, generic ELM327, and other Bluetooth adapters are outside this build. |
| 1 | USB-C **data** lead with a plug that fits your computer | The board may include it. A charge-only lead can light the screen without connecting to a computer. |
| 1 | Regulated 5 V USB power source for the display | Check the vehicle USB outlet or use a suitable plug-in automotive USB supply. The CX gets its own power at the diagnostic socket. |
| 1 | Insulating case, fasteners suitable for that case, cable restraint and a stable mounting solution for in-car use | A nonconductive work surface is enough for bench checks. Check clearance with the cable connected before choosing a mount. |
| 1 | Windows 11 x64 PC or Mac running macOS 14 or later, with a USB port | [AudOBD Flasher](build.md) downloads about 600 MB of tools on its first run. |

Match the board against [ELEGOO’s module guide](https://wiki.elegoo.com/en/oshw-parts-%26-accessories/esp32-dispaly-introduction) and the [E32R28T specification](https://www.lcdwiki.com/res/E32R28T/E32R28T_E32N28T_Specification_V1.0.pdf). A bare TFT shield needs a separate controller. The E32N28T lacks the specified touch interface. Similar-looking boards can have different backlight and touch wiring.

## What will the whole build cost?

This US example uses a $28 allowance for a two-pack, even though you only need one display. We’ve budgeted $79.95 for a [new CX](https://www.obdlink.com/products/obdlink-cx/). Check the delivered prices before ordering. You can skip any parts you already own.

| Example basket in USD | Buying a CX | Reusing a CX |
| --- | ---: | ---: |
| Display two-pack allowance | $28.00 | $28.00 |
| Adapter | $79.95 | $0.00 |
| **Desk hardware subtotal** with included cable and existing USB | **$107.95** | **$28.00** |
| Allow $10 for a power supply or lead and $20 for DIY enclosure, cable restraint and mounting | $30.00 | $30.00 |
| Allow $10 combined for shipping and tax | $10.00 | $10.00 |
| **Illustrative total ready to mount** | **$147.95** | **$68.00** |

The power, mounting, shipping and tax amounts are estimates. The example assumes you have access to a computer and basic tools. Add those costs if needed. Skip purchases you can safely reuse.

**Your total** = display + CX if needed + data cable + USB power + case, fasteners and mount + tools + tax and delivery. Count shipping only once. The display includes the microcontroller. The standard build needs no soldering or memory card. A finished AudOBD case or mount is optional and separate from the software.

Next, [prepare the software on a computer](build.md).
