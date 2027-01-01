# Pair the OBDLink CX on the display

[Start here](../README.md) · [3 Assembly](assembly.md) → **4 Connect** → [5 Layouts](layouts.md)

Pair the display directly with your OBDLink CX. The gauge starts with an empty adapter list and saves the CX you confirm. The walkthrough uses simulated addresses. First pairing and reconnection with this touchscreen flow have been tested in simulation only.

## 1. Prepare the car and power

1. Park outside in a safe place, engage the parking brake and keep the vehicle stationary. Close other OBD apps and disconnect any competing gauge. Leave any engine start until you are outdoors, clear of people and obstructions. [CDC exhaust safety](https://www.cdc.gov/carbon-monoxide/about/)
2. Power the display with USB. Turn **Simulation** off if it is running. A fresh display should offer **Set up OBDLink CX**. If the tabs are hidden, tap once to bring them back.
3. Locate the vehicle’s diagnostic port using its manual. With ignition off, insert the CX squarely. Check it does not interfere with the pedals. Turn the ignition on according to the vehicle manual. The [CX opens bonding for five minutes after power-up](https://support.obdlink.com/support/solutions/articles/43000746707-obdlink-cx-adapter-notes). If that window has closed, power-cycle the adapter while safely parked.

## 2. Choose the adapter

| 1 · Tap **Car adapter** | 2 · Tap **Find adapters** |
| --- | --- |
| ![First boot with Car adapter highlighted](screens/cx-first.png) | ![Setup with no saved CX and Find adapters button](screens/cx-setup.png) |

Wait for the search to finish. Select the row belonging to your CX. Only matching CX names appear here. The name alone cannot authenticate the adapter. If several are nearby and you cannot identify yours, cancel. With the car safely parked, remove your CX, scan again and check which entry disappears. Reinsert it and rescan. Never guess.

| 3 · Verify the address and tap **Use this CX** | 4 · Check **Connection** |
| --- | --- |
| ![Confirming a fictional CX address](screens/cx-confirm.png) | ![Phone disconnected while the CX is connecting](screens/cx-connection.png) |

These are test frames with invented addresses. Use your own adapter. Results expire after one minute. Choose **Scan again** if needed. Scanning briefly pauses polling. Stay parked throughout setup.

## 3. Confirm both links

Go to **More → Settings → Tools → Connection**. Ignore the **Phone** row and the **Phones** menu on this shared screen. This standalone build leaves the phone service off. Check the other two lines separately.

- **OBDLink** should change to **Connected**. This confirms the gauge-to-adapter link.
- **Car** should show **Sending data** when the vehicle responds. Look for plausible voltage and coolant readings. RPM can be zero before the engine starts. With the engine safely idling outside, check that RPM roughly agrees with the cluster.
- Make sure the display has no **Simulation** or **Replay** banner. Restart the display while parked and check that it reconnects to the saved CX with the phone disconnected.

If pairing fails, use **Connection → Car adapter → Pair again**. Read the warning and confirm **Pair again** only for your adapter. This clears its saved bond on the gauge. Reopen the CX bonding window first. For a replacement CX, use **Find adapters** and confirm the new address.

If readings stay blank or the car shows a warning, stop testing, switch off safely and [troubleshoot](troubleshooting.md).

Next, [choose your dashboard](layouts.md).
