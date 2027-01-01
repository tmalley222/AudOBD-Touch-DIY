# Rewind, recording and replay

[Dashboard guide](layouts.md) · [Mac examples](suite.md) · [Privacy](../PRIVACY.md)

| What you want to do | What to use | Where the data lives |
| --- | --- | --- |
| Look back at the last 15 seconds | Rewind on the display | Temporary memory on the gauge |
| Replay and compare sample drives | AudOBD Suite on a Mac | Two generated files on the Mac |
| Test longer recordings on a spare board | [Experimental microSD build](../experiments/card/README.md) | Unencrypted files on a removable card |

## Compare two moments on the display

1. Power the display on the bench. Turn on **More → Settings → Simulation** and let the readings change for at least 15 seconds.
2. Open **Temps** and tap the curved **15** arrow. The graph freezes so you can move the cursor.
3. Tap **Set A** at one point, then move to a second point. Compare the values. Tap **Dashboard** to see the readings at the selected time.
4. Tap **Live** to resume. Switch off Simulation before using live data.

![Temperature traces in Rewind with the cursor and Set A button](screens/temps-rewind.png)

The standard gauge holds a rolling history. It clears that history when switching between simulation and live readings and when power is lost. Rewind does not create a full-drive file.

## Replay on a Mac

[Set up Suite](suite.md) and choose **Drives → Open examples**. Select **Example drive 1** and open **Analysis**. Move the cursor from 87 to 92 seconds, then choose **Compare** and add **Example drive 2**. The first trace has a five-second gap. The second continues across that interval. Missing readings should stay blank.

For a card recording, copy the original file to private storage first. Open **Import files…** in Suite, choose a copy of the `.aod` file and review the duration and any missing frames. Use **Export CSV** for the channels you want to inspect. Keep the original file for replay.
