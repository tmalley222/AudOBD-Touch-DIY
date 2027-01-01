# Make your first dashboard

[Start here](../README.md) · [4 Connect](connect.md) → **5 Layouts** → [6 Rewind and replay](recording.md)

Use the bench simulation for this walkthrough, or make changes while parked. The images below come from the native display tests. The numbers are fictional.

| Drive page | Edit shared readings |
| --- | --- |
| ![Drive screen with RPM, boost, oil, coolant, charge air and voltage](screens/cx-live.png) | ![Six editable slots and the Cancel, Undo and Done controls](screens/grid-edit.png) |

## Start with temperatures

1. Tap **Drive**. If the page fills the glass, tap once to restore the controls. Tap **Layout** at the top left to browse the current tab’s styles.
2. For a six-reading example, choose **More → Drive layout → Layout** and select **Grid**. Reopen **More → Drive layout**.
3. Choose **Edit shared Drive readings** or **Edit this layout**. Shared edits affect other shared Drive styles. A change confined to a layout affects only that layout.
4. Tap a tile, then **Replace** or **Choose a reading** at the bottom. Pick a temperature such as **Oil**. Try **Coolant** in a second tile. Drag a tile onto another to swap their positions.
5. Use **Undo** to reverse a change, **Cancel** to abandon it, or **Done** to save. Reopen **Drive** and check the selection. Restart the gauge once to check persistence.
6. Under **More → Settings → Units**, choose the units you recognize. Use **Appearance** for brightness and full-screen timing. If edits are locked, check **Settings → Touch**.

## Read the other tabs

| Tab | A good first check |
| --- | --- |
| Drive | Select a layout and tap a reading for details. |
| Power | Compare boost history with the commanded value when available. |
| Temps | Select **Warm-up** or **Temp zones** to compare temperatures. |
| Fuel | Select **Mixture** or **Bank readings** to compare channels. |
| More | Open settings, analysis, a trip summary or a snapshot. |

**Missing is different from zero.** A dash may mean no new reply, a missing input for a calculation or an unsupported reading. A question mark or **likely** marks an uncertain signal identity. The catalogue separates decode confidence, physical meaning and observed support. Treat calculated values and all warnings as supplemental. Avoid drawing a diagnosis from one reading.

## Look back without making a recording

![A frozen temperature trace with the time cursor and Set A control](screens/temps-rewind.png)

Tap the curved **15** arrow on a live page to open **Rewind**. Move the cursor along the trace, try **Set A** and move again to compare two instants. **Dashboard** shows values at the selected time. Tap **Live** to return. This short history is held in memory. Power loss clears it.
