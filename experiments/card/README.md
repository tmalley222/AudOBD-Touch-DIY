# Optional microSD recording experiment

**Bench prototype for a spare ELEGOO E32R28T.** This separate build records to a microSD card and omits the phone link. Logging starts off at each power-up. Computer tests cover the writer and touchscreen controls. Card access and recovery on physical hardware are unverified. For live gauges and Rewind, use the [standard firmware](../../docs/build.md).

## Try it on the computer

Use the same Mac, Python 3.11+ and Arduino CLI setup as the main project. From the repository root, run the following commands. The first exercises synthetic samples and the touchscreen. The second compiles a separate sketch. Neither command flashes a display or reads a card.

```sh
bash experiments/card/test.sh
bash experiments/card/build.sh
```

Set `PYTHON_BIN=python3.12` before either command if that is your Python executable. Generated files stay under `build/card-host`, `build/card-sketch` and `build/card-firmware`. The synthetic `sample.aod` deliberately reports three missed frames so a reader can flag the recording as incomplete.

## Parked bench checklist

Use only a spare board and a spare, non-sensitive card. The following describes the intended behavior for hardware validation.

1. Insert the microSD card with the board powered off. The logger does not format cards. Power the board, select the CX on the display and stay parked.
2. Open **More → Settings → Tools → Connection → Card logging**. Logging starts **Off** at each power-up. Tap **Enable this boot** only if you want the gauge to store unencrypted vehicle data. Confirm **Ready**. A missing, unreadable or full card leaves the gauge usable without recording.
3. Check for **REC** in the normal live header. Two valid engine-speed samples over 400 and under 12,000 RPM within 2.5 seconds arm recording. Simulation and replay supply no samples to the writer. The card contains no phone GPS feed. The recording still contains sensitive vehicle data.
4. While parked, tap the card indicator or return to **Card logging**. Tap **Finish logging** and keep power connected until it says **Closed**. A file can also close after 65 seconds without qualifying RPM or at the size limit. The recorder remains armed until you finish logging. Restart to enable another session after closing.
5. Power off before removing the card. Use a separate reader and copy the `.aod` files from the card's `AUDOBD` directory to private storage. Open a copy in the [desktop Suite](../../suite/README.md) using **Import files…**. Check elapsed time, gaps and incomplete flags. No USB transfer, OTA update or clock synchronization is included.

A power interruption can lose buffered readings or corrupt the filesystem. The writer periodically flushes blocks and the reader can recover some complete blocks from an interrupted file. Keep originals private and never rely on this prototype as your only record.
