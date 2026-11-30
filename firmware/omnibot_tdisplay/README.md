# Omnibot T-Display Firmware (`v0.1.1`)

PlatformIO project for the **LilyGO TTGO T-Display** (original ESP32, 4 MB flash, 240×135 ST7789 display).

## Features

- Connects to **original and clone DualShock 3 / Sixaxis** controllers over Bluetooth Classic.
- Automatically applies the Bluedroid `cfg.ssp_en = false` patch in [`scripts/patch_ps3_ssp.py`](scripts/patch_ps3_ssp.py) before compilation so clone controllers do not disconnect after 2 s with `reason=0x116`.
- Configures `TFT_eSPI` for TTGO T-Display (`USER_SETUP_ID=25`) directly via `platformio.ini` build flags (no manual library file edits needed).
- Displays the active ESP32 Bluetooth MAC address on the waiting screen (indicating whether it is the factory MAC or a custom NVS override).
- **Serial BT MAC CLI (`115200` baud):** Enter a MAC address directly (e.g. `41:43:00:00:03:A6` or `mac XX:XX:XX:XX:XX:XX`) in any serial terminal or ESP Web Tools **Logs & Console** to save a custom ESP32 BT MAC in NVS and automatically reboot with it. Send `mac reset` to restore the factory MAC, `status` to inspect current/factory MACs, `reboot` to restart, or `help`.
- Implements the `ControlMode` safety foundation (`SAFE_STOP`, `MANUAL_DS3`, `AUTO_SERIAL_ARMED`) toggled with `START` and cut off immediately with `SELECT` or link loss.

## Build & Flash

```bash
cd firmware/omnibot_tdisplay
pio run -t upload
pio device monitor
```

Or flash precompiled binaries directly from the project's GitHub Pages website using **ESP Web Tools**.
