# Try AudOBD Suite on a Mac

[Start here](../README.md) · [Rewind and replay](recording.md) · [USB updates](recovery.md)

Explore two sample drives without connecting a car or a display. AudOBD Suite runs the charts, CSV export and a virtual gauge on your Mac. Its installer is a simulation. To install firmware on a physical display, use the separate [DIY Flasher over USB](build.md).

## Build the desktop demo

Use a Mac with macOS 14 or later, Xcode with Swift 6, Python 3 and a recent [stable Rust toolchain](https://www.rust-lang.org/tools/install) with Cargo. Run from the repository root.

```sh
cd suite
python3 scripts/examples.py
cargo build --locked -j 2
mkdir -p build
cp target/debug/audobd-engine build/engine-host
swift run --package-path macOS -j 2 AudOBDFlasher
```

The Python script creates two artificial recordings in the ignored `examples/` directory. Run it **before Cargo** because the Rust engine embeds those two files at compile time. If you change the engine, rebuild and copy it again. The Swift package looks for the helper at `suite/build/engine-host`.

## Follow one missing stretch of data

1. Open **Drives → Open examples** or use **Open Example Drives** in the menu. Select **Example drive 1**.
2. In **Analysis**, look around 90 seconds. The generator intentionally leaves out 50 consecutive frames from 87 to just before 92 seconds. A gap should remain visible.
3. Choose **Compare** and select **Example drive 2**. Move the cursor across the same interval. The other drive continues there. This is a useful test of how the viewer handles missing values.
4. Try **Export CSV** for selected channels. Only use the example data for a first export.

## Practice an interruption

Open **Device → Try demo gauge**. Change a setting and choose **Save to gauge**. These changes belong to the virtual gauge. Try **Updates → Simulate update**. For the first-install exercise open **Updates → Install… → Try demo → USB interruption**. Follow the simulated blue-circle prompt and retry. This tests the interface and state transitions in memory. It cannot recover a real display.

## Optional local imports

Use **Import files…** for a supported drive folder, original sample CSV or Suite `.aod` file. Keep `recording.jsonl`, `drive.json` and `catalogue.json` together. Analysis exports are different from the original sample CSV. Preserve the originals.

Suite copies accepted recordings to **Application Support → AudOBD Suite DIY → Drives** in your user Library. These copies are local and unencrypted by Suite. Imported journals can contain precise routes even when a chart omits them. Read [Privacy](../PRIVACY.md) before importing anything personal.

For development checks, see [Contributing](../CONTRIBUTING.md).
