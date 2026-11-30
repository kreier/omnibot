# DualShock 3 Setup, Clone Fix & Browser Pairing Guide

Omnibot uses a PlayStation 3 **DualShock 3 / Sixaxis** controller over **Bluetooth Classic** as its primary manual controller and remote safety cut-off.

## 1. How DualShock 3 Pairing Works

Unlike standard Bluetooth peripherals, a DualShock 3 **does not** pair via a normal Bluetooth inquiry/scan. Instead:

1. The controller stores **one target host Bluetooth MAC address** in internal memory.
2. When you press the **PS** button, the controller initiates a Bluetooth Classic connection *directly to that stored host MAC address*.
3. Therefore, pairing means **writing the ESP32's Bluetooth MAC address into the DualShock 3 over USB** (or configuring the ESP32 to spoof the MAC already stored in the controller via `Ps3.begin("XX:XX:XX:XX:XX:XX")`).

> **Tip:** Omnibot `v0.1.1` prints the active ESP32 Bluetooth MAC directly on the **T-Display screen** while waiting for a connection, and also lets you **change the ESP32's Bluetooth MAC at runtime over Serial (`115200` baud)**! Just connect via ESP Web Tools **Logs & Console**, `pio device monitor`, or any serial terminal, enter `XX:XX:XX:XX:XX:XX` (or `mac XX:XX:XX:XX:XX:XX`), and the T-Display saves it in NVS and reboots with that BT MAC (`mac reset` restores the factory MAC). This lets you pair stubborn controllers without reprogramming them over USB.

## 2. Original vs. Clone Controllers

| Behavior | Original Sony DS3 (`054c:0268`) | Tested Clone DS3 (`045e:028e`) |
|---|---|---|
| USB Identification | Sony PS3 HID gamepad | Microsoft Xbox 360 (`045e:028e`) |
| `SixAxisPairTool` (Windows) | Works | Often does **not** detect the clone |
| USB Report `0xF2` / `0xF5` | Supported | **Supported** even in Xbox 360 mode |
| ESP32 `esp32-ps3` default firmware | Connects | **Fails after ~2 s with `reason=0x116`** |
| ESP32 `esp32-ps3` with `cfg.ssp_en = false` | Connects | **Connects and works** |

### Why Clones Failed with `0x116` (and the Fix)

With stock `Fork of PS3 Controller Host` (`1.1.1-idf5.4`) on Arduino ESP32 core `3.3.12` (ESP-IDF `5.5.5`), a GAP callback logs:

```text
ACL connect 41:42:D6:DC:EF:EA status=0x0
ACL disconnect reason=0x116
```

`0x116` is HCI reason `0x16` (*Connection Terminated by Local Host*). The ESP32 Bluedroid stack had **Secure Simple Pairing (SSP)** enabled by default (`ssp_en = true`), and the clone controller never responded to the SSP security check.

Disabling SSP in `Ps3Controller::begin()` resolves the issue:

```cpp
esp_bluedroid_config_t cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
cfg.ssp_en = false;
if (esp_bluedroid_init_with_cfg(&cfg)) {
    log_e("esp_bluedroid_init failed");
    return false;
}
```

In this repository's PlatformIO project (`firmware/omnibot_tdisplay`), [`scripts/patch_ps3_ssp.py`](../firmware/omnibot_tdisplay/scripts/patch_ps3_ssp.py) applies this patch automatically before compilation.

## 3. Arduino IDE vs. PlatformIO Notes

- **PlatformIO (recommended):** Everything is pre-configured in [`firmware/omnibot_tdisplay/platformio.ini`](../firmware/omnibot_tdisplay/platformio.ini) — both the `TFT_eSPI` T-Display pinout (`USER_SETUP_ID=25`) and the `cfg.ssp_en = false` patch are handled automatically.
- **Arduino IDE:**
  1. In `TFT_eSPI/User_Setup_Select.h`, uncomment `#include <User_Setups/Setup25_TTGO_T_Display.h>` (and comment out the default `#include <User_Setup.h>`).
  2. In `Ps3Controller.cpp` (`Fork of PS3 Controller Host`), apply the `cfg.ssp_en = false` block shown above.
  3. Include `extern "C" bool btInUse() { return true; }` in the sketch.

## 4. Programming the DualShock 3 MAC Address

### Option A: Python Scripts (`ds3read.py` / `ds3write.py`, Linux & macOS)

Run the standalone scripts in [`firmware/dualshock3/ds3read.py`](../firmware/dualshock3/ds3read.py) and [`firmware/dualshock3/ds3write.py`](../firmware/dualshock3/ds3write.py) (requires `python3-usb` / `pyusb`). They automatically detect both original Sony (`054c:0268`) and Xbox-mode clone (`045e:028e`) controllers (or custom `--vid`/`--pid`) and call `detach_kernel_driver(0)` so `0xF5` control transfers succeed even when `xpad` or `hid-sony` has claimed the controller.

### Option B: Browser DS3 Host MAC Programmer

The GitHub Pages site includes separate **Original Sony DS3 (WebHID)** and **Clone DS3 (WebUSB)** sections:

1. **Original Sony DS3 (`054c:0268`) via WebHID:**
   - WebUSB **always blocks** HID interfaces (`0x03` is a WebUSB protected interface class), so WebHID (`navigator.hid`) is used instead.
   - Because WebHID `sendFeatureReport(0xf5, data)` automatically prepends the 1-byte report ID (`0xF5`), the payload passed is 7 bytes (`[0x01, mac0..mac5]`), forming the standard 8-byte feature report `[0xF5, 0x01, mac0..mac5]`.
   - On macOS, some clones also enumerate in PS3 HID mode and may work via this WebHID panel.
2. **Xbox-Mode Clone (`045e:028e`) via WebUSB:**
   - Because `045e:028e` uses vendor-specific USB interface class `0xFF` (not HID class `0x03`), Chromium allows WebUSB to list it.
   - **However**, WebUSB **cannot detach an OS kernel driver** (`detach_kernel_driver` does not exist in WebUSB):
     - **Windows:** `xusb22.sys` binds automatically, causing `device.open()` to fail with `Access denied` unless you temporarily bind the device to **WinUSB** using [Zadig](https://zadig.akeo.ie/) (which disables normal Xbox gamepad use until reverted).
     - **Linux:** The kernel `xpad` driver binds automatically, so `claimInterface(0)` fails unless you first run `sudo modprobe -r xpad` and grant udev permissions.
     - **macOS:** Some clones enumerate under a different VID/PID (use the *"Show all USB devices"* checkbox) or in PS3 HID mode (try the Original DS3 WebHID panel instead).

### Option C: Change the ESP32 BT MAC via Serial (No USB Controller Tool Needed)

If your OS blocks USB access to a clone controller, connect the T-Display over USB Serial at `115200` baud (or click **Logs & Console** in ESP Web Tools) and enter the host MAC address already stored in the controller (e.g. `41:43:00:00:03:A6`). The T-Display saves it in NVS and reboots with that Bluetooth MAC address. Send `mac reset` at any time to restore the ESP32's factory Bluetooth MAC.
