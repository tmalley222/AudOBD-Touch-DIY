# Update or recover a display

[Start here](../README.md) · [Install with Flasher](build.md) · [Troubleshooting](troubleshooting.md)

**Use [AudOBD Flasher for Windows and Mac](build.md) for USB updates.** It replaces the software on your display without a backup. AudOBD Suite uses a virtual display for practice.

## Before changing software

1. Park and disconnect the display from the vehicle. Write down the current version under **More → Settings → Tools → About**. Note your layout and units. Avoid photographing device addresses.
2. Make a private note of the settings and layouts you want to restore.
3. Keep the last known-working checkout and matching build files outside Git. Verify the target is a spare 4 MB E32R28T and that replacing its contents is acceptable. Stop if the existing software is valuable or unknown.
4. Extract the ZIP for your computer into its own folder. Launch [AudOBD Flasher](build.md) and wait for **Build complete**. Stop if the partition table, target, size or source check fails.

## USB update

Use the [Flasher instructions](build.md) with only the spare display on the bench. Keep computer power stable and close other tools using the port. A USB write can replace the boot selector and partition table. Do not rely on preserving settings or automatic rollback. After a clean reboot, repeat [the simulation check](assembly.md) and [stationary connection check](connect.md).

## If the transfer is interrupted

| What you see | What to do at the bench |
| --- | --- |
| Upload still in progress | Leave the cable attached until the tool finishes or reports failure. |
| No serial port | Try a known data cable directly on a second USB port. Check the board marking. Stop if the port is ambiguous. |
| Connection timeout | Close serial monitors. If the board has clearly labelled BOOT and RESET or EN buttons, hold BOOT, briefly press and release RESET, and release BOOT once the uploader connects. Follow the board manual if labels differ. |
| Black screen or restart loop after a confirmed failed write | Reidentify the port. Rebuild a previously verified compatible checkout and repeat the complete USB upload on that same spare board. Reset once and check the dashboard. |
| Wrong board, protection warning, unexpected flash size or repeated verification failure | Stop. Do not erase flash, change security fuses, guess offsets, force a downgrade or try unrelated images. Record the sanitized symptom and use [Support](../SUPPORT.md). |

Use [Espressif’s boot-mode reference](https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html) for the ESP32 download sequence. A spare display without a known-good image may need manufacturer support. Use a spare board for recovery testing. This procedure has no physical validation on this build.
