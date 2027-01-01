# Install AudOBD Touch with Flasher

[Start here](../README.md) · [1 Parts](parts.md) → **2 Install** → [3 Assembly](assembly.md) → [4 Connect](connect.md)

## [Download AudOBD Flasher for Mac](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/download/flasher-mac-2027-01-01/AudOBD-Touch-Mac.zip)

Use macOS 14 or later on Intel or Apple silicon. You need internet for the first run, a USB data cable and a **spare 4 MB ELEGOO E32R28T**. Leave the display unplugged. Flasher installs its own tools.

1. Unzip **AudOBD-Touch-Mac.zip** in Finder. Keep the folder together and double-click **AudOBD-Flasher.command**. Terminal opens to show progress.
2. Wait for **Build complete**. First launch downloads about 550 MB and can take several minutes. Flasher installs Python, Arduino CLI and the ESP32 tools for your account, checks the project and compiles the display software. Choose **Cancel** at the prompt to stop here.
3. Read [recovery](recovery.md). A USB install replaces the program, bootloader and partition metadata **without a backup**. Hardware installation and recovery still need testing. Keep boards with valuable software or unknown security settings disconnected.
4. Check the board marking, close serial tools and disconnect other USB serial adapters. When asked, plug in your spare E32R28T and choose **Find display**. Flasher looks for one new CH340 port. That identifies the USB adapter only. Cancel if you are unsure which display is connected.
5. Review the port and firmware version. Only choose **Install** if you are ready to replace the software. Keep USB connected and the Mac awake until **Upload complete**. Wait for the display to restart. [Check touch and Simulation](assembly.md) before attaching the case. For an interruption, follow [recovery](recovery.md).

### Using the GitHub ZIP or a clone

GitHub’s **Code → Download ZIP** includes the same launcher under `tools/`. Extract the ZIP. Open Terminal, type `cd ` with a space, drag the extracted folder into Terminal and press Return. Run one of these commands.

```sh
# Guided setup
bash tools/flash_mac.sh

# Or compile only, with no USB discovery or upload
bash tools/flash_mac.sh --build-only
```

### What gets installed

Flasher checks SHA-256 before unpacking each download. The [launcher](../tools/flash_mac.sh) pins a private copy of [Python 3.12](https://github.com/astral-sh/python-build-standalone/releases/tag/20261215). The [tool list](../tools/flasher.toml) pins Arduino CLI 1.6.1, its built-in tools and the classic ESP32 components of core 3.3.11. Other Arduino projects keep their existing settings. The cache is in `~/Library/Caches/AudOBDFlasher`. Removing that folder with Flasher closed makes the next launch download the tools again. Build output stays in `build/touch/` inside your extracted project.

If a download stops, reopen Flasher. It reuses completed packages. If macOS blocks a file, leave security protections on and check the download source. See [troubleshooting](troubleshooting.md).

## Manual setup for developers

Use these steps only if you prefer your own tools. Steps 1–3 work without a display. To explore the sample drives without a display, [try AudOBD Suite](suite.md).

### 1. Get a clean working copy

Use a Mac with a terminal, Git, Xcode Command Line Tools, Python 3.11 or newer and Arduino CLI. Open Terminal. If you downloaded a ZIP, unzip it first. Change into the folder containing `README.md` and `release.toml`. One way to set the directory is to type `cd ` with a space, drag the folder into Terminal, then press Return. Run one block at a time. Stop on an error.

```sh
pwd
ls README.md firmware/audobd/audobd.ino
git --version
clang++ --version
python3 -c 'import sys, tomllib; print(sys.version)'
arduino-cli version
```

If a command is missing, install [Command Line Tools](https://developer.apple.com/xcode/resources/), [Python for macOS](https://www.python.org/downloads/macos/) or [Arduino CLI](https://docs.arduino.cc/arduino-cli/installation/). If `python3` is older and `python3.12` is installed, use `python3.12` for every Python command and `export PYTHON_BIN=python3.12` for the build script. No Python packages are required for the basic checks.

### 2. Install the matching board support

Install these versions once in an Arduino CLI environment. A different ESP32 core can change Bluetooth behavior. If another project needs different versions, use a separate Arduino CLI configuration. The script accepts `ARDUINO_CONFIG_FILE`.

```sh
ESP_INDEX=https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index --additional-urls "$ESP_INDEX"
arduino-cli core install esp32:esp32@3.3.11 --additional-urls "$ESP_INDEX"
arduino-cli core list
```

Look for `esp32:esp32` version `3.3.11`. The board index comes from [Espressif](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html). The project uses the ESP32 core’s BLE stack. Do not add another BLE library.

### 3. Check and compile without a display

```sh
python3 tools/check.py
bash tools/build_touch.sh
```

The script selects **ESP32 Dev Module**, `AUDOBD_TOUCH=1`, `AUDOBD_MONITOR=1` and the custom [4 MB partition table](../firmware/audobd/partitions_touch.csv). It checks generated files and both application slots. Look for `Touch image`, a limit of **1,835,008 bytes** and a SHA-256 digest. The image is under `build/touch/`. A successful compile leaves the display untouched.

Do not flash a sketch built with default Arduino IDE settings. Shared files also contain hardware branches for other gauges. A default partition table or different pin map can prevent booting.

### 4. Optional USB install on a spare board

Read [recovery](recovery.md) first. Keep the display on the bench and identify the port before proceeding.

Flashing replaces the existing program, bootloader and partition metadata. Recovery may require a known-good image. Keep a board with valuable contents or unknown protection settings disconnected. Use a spare with no data you need to preserve. Never connect a vehicle or CX for this step.

1. Run `arduino-cli board list` with the display unplugged.
2. Attach the display by USB data cable. Run the same command again. Identify the **one new serial port**. A USB bridge may appear as an unknown board. Cross-check the model on the PCB.
3. Unplug it once and verify that exact port disappears. Reconnect and recheck. Stop if more than one device changes or if no port appears. Close serial monitors.
4. In the next block, replace `/dev/cu.REPLACE_ME` with the port you just verified. This is the only step that writes to hardware.

```sh
PORT=/dev/cu.REPLACE_ME
arduino-cli upload --fqbn esp32:esp32:esp32:PartitionScheme=custom \
  --port "$PORT" --input-dir "$PWD/build/touch" firmware/audobd
```

Wait for successful completion and reset before unplugging. [Arduino CLI upload reference](https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_upload)

If the display stays black or the upload fails, [check power and the port](troubleshooting.md). Stop if you cannot identify the board. There is no factory restore image in this download.

Continue to [bench checks and assembly](assembly.md).
