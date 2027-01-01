# Install AudOBD Touch with Flasher

[Start here](../README.md) · [1 Parts](parts.md) → **2 Install** → [3 Assembly](assembly.md) → [4 Connect](connect.md)

## Download AudOBD Flasher

| Download | Install |
| --- | --- |
| **[Windows 11 · x64](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/download/flasher-0.2.0/AudOBD-Flasher-Windows-x64.msi)** | Open the installer, choose **Install** and open AudOBD Flasher from Start. |
| **[Mac · macOS 14 or later](https://github.com/tmalley222/AudOBD-Touch-DIY/releases/download/flasher-0.2.0/AudOBD-Flasher-Mac.dmg)** | Open the disk image, drag **AudOBD Flasher** to **Applications**, then open it there. |

The Mac app supports Intel and Apple silicon. Windows requires an Intel or AMD 64-bit PC. These builds have no verified publisher signature. macOS may block the app because it hasn’t been notarized. [Check your download](release.md) if your computer warns you.

### Set up the app

1. Leave the display unplugged and open **AudOBD Flasher**. Choose **Start setup**. Flasher downloads and verifies about 600 MB of tools on the first run. Allow several minutes and at least 3 GB of free disk space.
2. Wait for **Build complete** and **Connect your display**. You can select **Cancel** and close Flasher here. Nothing has been written.
3. Before connecting, read the [recovery guide](recovery.md). Use a spare **4 MB ELEGOO E32R28T** with no software you need to keep. Physical installation and recovery still need testing.

### Install over USB

1. Check the model printed on the board, close serial tools and disconnect other USB serial adapters. Connect the display directly with a USB-C data cable and click **Find display**.
2. Review the port and version. Flasher checks for one new CH340 USB adapter. This alone cannot identify the display. If anything looks wrong, cancel.
3. Installation replaces the existing program, bootloader and partition metadata **without a backup**. Only confirm the checkbox and click **Install** if you are ready to overwrite this board.
4. Keep your computer awake and USB connected until **Upload complete**. Wait for restart and [check the touchscreen in Simulation](assembly.md).

### Build without a display

The app lets you stop after the build. If you prefer the command line, open a terminal in a clone of this repository or in the extracted GitHub source ZIP. Omit `--build-only` to start guided setup.

**Windows PowerShell**

```powershell
.\tools\flash_windows.cmd --build-only
```

**Mac Terminal**

```sh
bash tools/flash_mac.sh --build-only
```

### What gets installed

The [Windows](../tools/flash_windows.cmd) and [Mac](../tools/flash_mac.sh) launchers download a private copy of [Python 3.12](https://github.com/astral-sh/python-build-standalone/releases/tag/20261215). The [Windows tool list](../tools/flasher_windows.toml) and [Mac tool list](../tools/flasher.toml) pin Arduino CLI 1.6.1, its built-in tools and the classic ESP32 components of core 3.3.11. Flasher checks SHA-256 before unpacking each download. Other Arduino projects keep their settings.

The apps build in a temporary working folder and remove it when setup ends. A command-line build keeps its output in `build/touch/`. Flasher caches tools in `%LOCALAPPDATA%\AudOBD` on Windows and `~/Library/Caches/AudOBDFlasher` on Mac. To reset the tools, close Flasher and remove only its cached tool folders. Keep any backups.

If a download stops, reopen Flasher to reuse completed packages. If your computer blocks a file, leave security protections on and [verify the download](release.md). See [troubleshooting](troubleshooting.md).

### Removing Flasher

On Mac, quit the app and move **AudOBD Flasher** from Applications to the Trash. On Windows, use **Settings → Apps → Installed apps → AudOBD Flasher → Uninstall**. The downloaded tools stay in the cache listed above until you remove them.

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
