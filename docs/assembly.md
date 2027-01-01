# Bench power and assembly

[Start here](../README.md) · [1 Parts](parts.md) → [2 Install](build.md) → **3 Assembly** → [4 Connect](connect.md)

Put the board on a dry, nonconductive surface. Keep the adapter out of the car during the first display check.

```mermaid
flowchart LR
    A["Computer during setup"] -->|"USB data + 5 V"| D["E32R28T display"]
    B["Vehicle USB during use"] -->|"5 V · one source at a time"| D
    C["Vehicle diagnostic socket"] -->|"vehicle power + data"| E["OBDLink CX"]
    E <-->|"Bluetooth LE"| D
```

The adapter and display have independent power. No physical wire runs between them. The E32R28T USB-C connector provides power and programming access. See the [board manual, Type-C interface](https://www.lcdwiki.com/res/E32R28T/2.8inch_ESP32-32E_E32R28T_E32N28T_User_Manual.pdf#page=10). **Never feed vehicle 12 V into the board.** Leave the battery connector and exposed pins alone. This guide covers USB power only.

## Prove the screen works before mounting

1. Check the board marking against [the parts guide](parts.md). Inspect the USB socket, display ribbon and glass for damage. Leave the display unplugged until Flasher asks you to connect it.
2. [Install with AudOBD Flasher](build.md) on a spare board. On restart expect a landscape dashboard or the connection screen. A factory graphics demo means the new software has yet to boot.
3. Tap to restore the controls if they are hidden. From **More → Settings → Simulation**, turn **Simulation** on. Confirm the banner appears, RPM changes and you can open **Temps**, then return to **Drive**. Use the supplied stylus or a gentle deliberate press. This is a resistive screen.
4. Turn simulation off. Restart the display. Without a car, expect a waiting state or blank readings. Simulated values are for display checks only. They must never count as live evidence.
5. If the screen stays dark or taps miss their targets, [diagnose the display](troubleshooting.md) while it is still accessible.

## Fit a case and route the cable

1. Disconnect USB. Dry-fit the unpowered board in an insulating housing. Line up the display window and the USB opening. Leave room for the full plug and a gentle cable bend.
2. Support the board at its designed mounting points. Keep metal clear of pads, the antenna area free of obstructions and the glass free of pressure. Check fastener length against your own case. Stop if the board bows, if the bezel presses the touch layer or if the ribbon catches.
3. Reconnect briefly. Check all four corners respond and that closing the case did not create phantom taps. Unplug again before adjusting.
4. With the car parked, secure the assembly and restrain the cable. Consult the vehicle manual for airbag deployment areas. Keep the mount and cable clear of airbags, the driver's view, instruments, steering, shifter and pedals. Keep the diagnostic plug clear of the driver's feet. If you cannot secure it, keep the project on the bench.
5. Plug the display into a regulated USB supply. Check what happens when the car shuts down. If USB stays live, unplug the display when parked. Treat the board as hobby electronics. Remove it from extreme heat and direct sun.

Use the factory instruments and warnings for vehicle decisions. Make adjustments and review recordings while parked. [NHTSA distracted driving guidance](https://www.nhtsa.gov/risky-driving/distracted-driving)

Next, [connect the adapter](connect.md).
