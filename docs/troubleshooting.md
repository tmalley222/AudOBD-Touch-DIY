# Find where the connection stopped

[Start here](../README.md) · [Pairing walkthrough](connect.md) · [Recovery](recovery.md)

Work while parked. The USB cable powers the display. Bluetooth links the display to the CX. Check each connection separately.

| Symptom | Check first | Then try |
| --- | --- | --- |
| Flasher download or verification stopped | Check internet access and available disk space. Open the launcher again. | For a damaged cache, close Flasher and follow the [cache instructions](build.md#what-gets-installed). Retry with a fresh download. Stop on repeated checksum failures. |
| Flasher starts but cannot build | Keep all files in the same extracted folder. Check the first error in the command window. | Try a fresh copy in Downloads. Keep your Arduino settings unchanged. |
| Windows shows no new COM port | With the display connected, check **Device Manager → Ports (COM & LPT)** for a CH340. | If the driver is missing, check **Windows Update → Advanced options → Optional updates**. Flasher does not install drivers. Avoid unofficial driver downloads. |
| Blank display | Is the board marked **ELEGOO E32R28T**? | Use a known USB supply and data lead. Remove the case on the bench and inspect the connector. Recheck the Touch build and partition table. |
| Display lights but the computer sees no port | Unplug other USB serial devices. Connect the display only at **Find display**. | Change the cable, bypass hubs, close serial tools. Identify the board's USB bridge before installing any manufacturer driver. |
| Wrong colors, white screen or no touch | Verify the board and that the build used both Touch and Monitor flags. | Stop on a mismatched revision. A similar pinout is insufficient. |
| A tap only brings back tabs | Full-screen mode hides controls. | Tap once to reveal controls, then tap the item. For missed taps use **More → Settings → Tools → Test touch**, then **Align touch** if needed. |
| **No OBDLink CX found** | Turn off simulation. Close the OBDLink app, other gauge apps and diagnostic tools. | Replug your CX, turn the ignition on and scan again from **Car adapter**. A CX that advertises without a recognizable name may be hidden. |
| CX listed but keeps connecting | Check you chose your own CX within the five-minute window. | Replug it while parked, then use **Connection → Car adapter → Pair again** and confirm. |
| **Connected** but no readings | Open **More → Settings → Tools → Connection**. Check **Car** separately from **OBDLink**. | Check ignition and the [test vehicle](parts.md). Never assume an unsupported controller has the same readings. |
| A number is frozen or missing | Check for Simulation, Replay, a stale connection, a missing reference pressure or an unverified reading. | Compare a core reading such as RPM. Do not interpret a dash as zero. |
| Settings appear unchanged | Check whether the layout is locked. | Make one change on the display and reopen that page to verify it. |
| Startup options and updates | This build includes **Sweep**, **Redline** and **Off** on a blank board. | Change the animation in **Startup**. For a new firmware version, follow [USB updates and recovery](recovery.md). |
| Suite says it cannot open the helper | Check that the `examples` script ran before Cargo. | Rebuild and copy `audobd-engine` to `suite/build/engine-host` as shown in [Suite](suite.md). |

If the gauge resets, note the version and reset reason under **Tools → About** before changing software. A serial monitor at 115200 baud can help a developer locally. Never post its raw output. [Prepare a safe report](../SUPPORT.md).
