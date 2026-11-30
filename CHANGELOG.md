# Changelog

All notable changes to this project will be documented in this file.

## [0.1.1] - 2026-11-30

### Added
- **Serial BT MAC configuration on T-Display (`firmware/omnibot_tdisplay`)**: Send a Bluetooth MAC address (e.g. `41:43:00:00:03:A6` or `mac XX:XX:XX:XX:XX:XX`) over 115200-baud Serial after boot to save a custom ESP32 BT MAC in NVS and automatically reboot with it (`mac reset` restores the factory BT MAC; `status` / `help` / `reboot` also supported).
- Standalone PyUSB CLI scripts [`firmware/dualshock3/ds3read.py`](firmware/dualshock3/ds3read.py) and [`firmware/dualshock3/ds3write.py`](firmware/dualshock3/ds3write.py) supporting both original Sony (`054c:0268`) and Xbox-mode clone (`045e:028e`) DualShock 3 controllers (plus `--vid`/`--pid`), staged for direct download on the GitHub Pages site.

### Fixed
- **WebHID Original DS3 MAC write off-by-one bug** (`docs/app.js`): `sendFeatureReport(0xf5, ...)` automatically prepends report ID `0xF5`; sending 7 payload bytes `[0x01, ...mac]` instead of 8 bytes `[0x01, 0x00, ...mac]` fixes the shifted `00:...` leading byte and truncated last byte.
- **Website DS3 Programmer UX** (`docs/index.html`, `docs/style.css`, `docs/app.js`): Separated Original Sony DS3 (WebHID) and Clone DS3 (WebUSB) Read/Write controls into distinct panels, made the output log box expandable/resizable with Expand/Clear controls, added an optional "Show all USB devices" WebUSB filter, and added clearer OS driver guidance for Windows `open(): Access denied` (`xusb22.sys` vs WinUSB).

## [0.1.0] - 2026-11-25

### Added
- Initial **LilyGO T-Display (ESP32)** PlatformIO firmware (`firmware/omnibot_tdisplay`) with:
  - 240×135 ST7789 TFT telemetry UI (waiting screen displaying ESP32 BT MAC, connected stick visualizers, L2/R2 analog bars, battery indicator, active buttons).
  - DualShock 3 / Sixaxis Bluetooth Classic support for both original Sony controllers and clones via automated `cfg.ssp_en = false` Bluedroid patch (`scripts/patch_ps3_ssp.py`).
  - `ControlMode` safety gate foundation (`SAFE_STOP`, `MANUAL_DS3`, `AUTO_SERIAL_ARMED`) controlled via `SELECT` (cut-off) and `START` (mode toggle), plus fail-safe on disconnect.
- System architecture documentation (`docs/architecture.md`), project roadmap (`docs/roadmap.md`), DualShock 3 pairing guide (`docs/ds3-pairing.md`), and ADRs (`docs/adr/`).
- GitHub Pages site (`docs/`) with ESP Web Tools firmware flasher and experimental WebUSB/WebHID DualShock 3 MAC programmer.
- GitHub Actions workflow (`.github/workflows/pages.yml`) to compile the firmware and deploy GitHub Pages.
