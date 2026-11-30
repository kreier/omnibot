#include <Arduino.h>
#include <Preferences.h>
#include <Ps3Controller.h>
#include <TFT_eSPI.h>
#include <ctype.h>
#include <esp_err.h>
#include <esp_gap_bt_api.h>
#include <esp_mac.h>

#ifndef FW_VERSION
#define FW_VERSION "0.1.1"
#endif

extern "C" bool btInUse() {
  return true;
}

static const char* PREF_NAMESPACE = "omnibot";
static const char* PREF_KEY_BT_MAC = "bt_mac";

TFT_eSPI tft = TFT_eSPI();

volatile bool dataUpdated = false;
volatile bool stateChanged = true;
bool isConnected = false;

String factoryBtMacStr = "";
String savedCustomMacStr = "";
String activeBtMacStr = "";
String macApplyError = "";
bool usingCustomMac = false;

// Foundation for future autonomous serial override (e.g. Jetson Nano):
// When remoteOverrideActive is true (default / toggled via START), external
// serial drive commands are ignored; pressing SELECT triggers E-STOP cut-off.
enum class ControlMode : uint8_t {
  SAFE_STOP = 0,
  MANUAL_DS3 = 1,
  AUTO_SERIAL_ARMED = 2
};

ControlMode controlMode = ControlMode::MANUAL_DS3;
bool prevStart = false;
bool prevSelect = false;

unsigned long lastDraw = 0;
const unsigned long DRAW_INTERVAL_MS = 40; // ~25 FPS to prevent flicker

bool parseMacString(const String& raw, uint8_t out[6]) {
  char hex[13];
  size_t count = 0;
  for (size_t i = 0; i < raw.length(); i++) {
    char c = raw[i];
    if (c == ':' || c == '-') {
      continue;
    }
    if (isspace(static_cast<unsigned char>(c))) {
      continue;
    }
    if (!isxdigit(static_cast<unsigned char>(c)) || count >= 12) {
      return false;
    }
    hex[count++] = c;
  }
  if (count != 12) {
    return false;
  }
  hex[12] = '\0';

  for (int i = 0; i < 6; i++) {
    char pair[3] = {hex[i * 2], hex[i * 2 + 1], '\0'};
    out[i] = static_cast<uint8_t>(strtoul(pair, nullptr, 16));
  }
  return true;
}

String formatMacBytes(const uint8_t mac[6]) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
}

void printSerialHelp() {
  Serial.println("----------------------------------------");
  Serial.println("Serial BT MAC commands (115200 baud):");
  Serial.println("  XX:XX:XX:XX:XX:XX      Set custom ESP32 BT MAC & reboot");
  Serial.println("  mac XX:XX:XX:XX:XX:XX  Set custom ESP32 BT MAC & reboot");
  Serial.println("  mac reset              Restore factory BT MAC & reboot");
  Serial.println("  status                 Show active/factory MAC & link state");
  Serial.println("  reboot                 Restart T-Display");
  Serial.println("  help                   Show this help");
  Serial.println("----------------------------------------");
}

void printMacStatus() {
  Serial.printf("Active BT MAC : %s (%s)\n",
                activeBtMacStr.c_str(),
                usingCustomMac ? "CUSTOM - NVS" : "FACTORY");
  if (factoryBtMacStr.length() > 0) {
    Serial.printf("Factory BT MAC: %s\n", factoryBtMacStr.c_str());
  }
  if (savedCustomMacStr.length() > 0) {
    Serial.printf("Saved NVS MAC : %s\n", savedCustomMacStr.c_str());
  }
  if (macApplyError.length() > 0) {
    Serial.printf("Last MAC Error: %s\n", macApplyError.c_str());
  }
  Serial.printf("DS3 Link      : %s\n", isConnected ? "CONNECTED" : "WAITING");
}

void showRebootSplash(const char* title, const String& detail) {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 240, 22, TFT_DARKCYAN);
  tft.setTextColor(TFT_WHITE, TFT_DARKCYAN);
  tft.setTextDatum(ML_DATUM);
  tft.drawString("OMNIBOT v" FW_VERSION, 8, 11, 2);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawString(title, 120, 52, 2);

  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.drawString(detail, 120, 84, 2);

  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("Rebooting T-Display...", 120, 116, 1);
}

void saveCustomMacAndReboot(const uint8_t mac[6]) {
  String formatted = formatMacBytes(mac);
  Preferences prefs;
  if (!prefs.begin(PREF_NAMESPACE, false)) {
    Serial.println("[MAC] ERROR: Failed to open NVS Preferences for writing.");
    return;
  }
  prefs.putString(PREF_KEY_BT_MAC, formatted);
  prefs.end();

  Serial.printf("[MAC] Saved custom ESP32 BT MAC: %s\n", formatted.c_str());
  Serial.println("[SYS] Rebooting to apply new Bluetooth MAC...");
  showRebootSplash("BT MAC SAVED", formatted);
  Serial.flush();
  delay(400);
  ESP.restart();
}

void clearCustomMacAndReboot() {
  Preferences prefs;
  if (!prefs.begin(PREF_NAMESPACE, false)) {
    Serial.println("[MAC] ERROR: Failed to open NVS Preferences for clearing.");
    return;
  }
  prefs.remove(PREF_KEY_BT_MAC);
  prefs.end();

  Serial.println("[MAC] Cleared custom BT MAC. Restoring factory MAC...");
  Serial.println("[SYS] Rebooting...");
  showRebootSplash("FACTORY MAC RESTORED",
                   factoryBtMacStr.length() > 0 ? factoryBtMacStr : String("Default eFuse MAC"));
  Serial.flush();
  delay(400);
  ESP.restart();
}

void processSerialLine(String line) {
  line.trim();
  if (line.length() == 0) {
    return;
  }

  Serial.printf("> %s\n", line.c_str());

  String lower = line;
  lower.toLowerCase();

  if (lower == "help" || lower == "?") {
    printSerialHelp();
    return;
  }

  if (lower == "status" || lower == "info" || lower == "mac") {
    printMacStatus();
    return;
  }

  if (lower == "reboot" || lower == "restart") {
    Serial.println("[SYS] Rebooting...");
    showRebootSplash("REBOOTING", activeBtMacStr);
    Serial.flush();
    delay(250);
    ESP.restart();
    return;
  }

  if (lower == "reset" || lower == "default" ||
      lower == "mac reset" || lower == "mac default" || lower == "mac clear") {
    clearCustomMacAndReboot();
    return;
  }

  String candidate = line;
  if (lower.startsWith("mac ")) {
    candidate = line.substring(4);
    candidate.trim();
  } else if (lower.startsWith("set ")) {
    candidate = line.substring(4);
    candidate.trim();
  }

  uint8_t parsedMac[6];
  if (parseMacString(candidate, parsedMac)) {
    saveCustomMacAndReboot(parsedMac);
    return;
  }

  Serial.printf("[CLI] Unrecognized input: '%s'\n", line.c_str());
  Serial.println("[CLI] Enter a 6-byte MAC like 10:52:1C:66:50:7E, 'mac reset', or 'help'.");
}

void handleSerialInput() {
  static char buf[64];
  static size_t len = 0;

  while (Serial.available() > 0) {
    char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (len > 0) {
        buf[len] = '\0';
        len = 0;
        processSerialLine(String(buf));
      }
    } else if (c == '\b' || c == 0x7F) {
      if (len > 0) {
        len--;
      }
    } else if (len < sizeof(buf) - 1 && isprint(static_cast<unsigned char>(c))) {
      buf[len++] = c;
    }
  }
}

void notify() {
  dataUpdated = true;
}

void onConnect() {
  isConnected = true;
  stateChanged = true;
  Ps3.setPlayer(1); // Lights up LED 1 on the controller
}

void onDisconnect() {
  isConnected = false;
  controlMode = ControlMode::SAFE_STOP; // Fail-safe: cut external & manual drive on link loss
  stateChanged = true;
}

const char* getBatteryText(int bat) {
  switch (bat) {
    case ps3_status_battery_charging: return "CHG";
    case ps3_status_battery_full:     return "FULL";
    case ps3_status_battery_high:     return "HIGH";
    case ps3_status_battery_low:      return "LOW";
    case ps3_status_battery_dying:    return "DYING";
    case ps3_status_battery_shutdown: return "OFF";
    default:                          return "---";
  }
}

const char* getModeText(ControlMode mode) {
  switch (mode) {
    case ControlMode::SAFE_STOP:         return "STOP";
    case ControlMode::MANUAL_DS3:        return "MAN ";
    case ControlMode::AUTO_SERIAL_ARMED: return "AUTO";
    default:                             return "----";
  }
}

void drawStickBox(int x, int y, int size, int8_t sx, int8_t sy, const char* label) {
  // Clear interior of box
  tft.fillRect(x + 1, y + 1, size - 2, size - 2, TFT_BLACK);
  tft.drawRect(x, y, size, size, TFT_DARKGREY);

  // Center crosshair
  int cx = x + size / 2;
  int cy = y + size / 2;
  tft.drawFastHLine(x + 2, cy, size - 4, 0x2104);
  tft.drawFastVLine(cx, y + 2, size - 4, 0x2104);

  // Map -128..127 to box coordinates
  int dotX = map(sx, -128, 127, x + 4, x + size - 5);
  int dotY = map(sy, -128, 127, y + 4, y + size - 5);
  tft.fillCircle(dotX, dotY, 3, TFT_CYAN);

  // Label below box
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setTextDatum(TC_DATUM);
  tft.drawString(label, cx, y + size + 3, 1);
}

void drawWaitingScreen() {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 240, 22, TFT_NAVY);
  tft.setTextColor(TFT_WHITE, TFT_NAVY);
  tft.setTextDatum(ML_DATUM);
  tft.drawString("OMNIBOT v" FW_VERSION, 8, 11, 2);

  tft.setTextDatum(MR_DATUM);
  tft.drawString("DS3 WAIT", 234, 11, 1);

  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("Waiting for controller...", 120, 48, 2);

  if (usingCustomMac) {
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.drawString("CUSTOM BT MAC (saved in NVS):", 120, 74, 1);
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
  } else {
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.drawString("ESP32 BT MAC (factory):", 120, 74, 1);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
  }
  tft.drawString(activeBtMacStr, 120, 94, 2);

  if (macApplyError.length() > 0) {
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.drawString("MAC err: " + macApplyError, 120, 112, 1);
  }

  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("Press PS btn | Serial: set MAC", 120, 126, 1);
}

void drawConnectedLayout() {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 240, 22, TFT_DARKGREEN);
  tft.setTextColor(TFT_WHITE, TFT_DARKGREEN);
  tft.setTextDatum(ML_DATUM);
  tft.drawString("PS3 CONNECTED", 8, 11, 2);
}

void updateControllerData() {
  // Handle START (toggle MAN <-> AUTO) and SELECT (immediate SAFE_STOP / E-STOP)
  bool curSelect = Ps3.data.button.select;
  bool curStart = Ps3.data.button.start;
  if (curSelect && !prevSelect) {
    controlMode = ControlMode::SAFE_STOP;
    Serial.println("[SAFETY] SELECT pressed -> SAFE_STOP (external serial cut off)");
  } else if (curStart && !prevStart) {
    controlMode = (controlMode == ControlMode::AUTO_SERIAL_ARMED)
                      ? ControlMode::MANUAL_DS3
                      : ControlMode::AUTO_SERIAL_ARMED;
    Serial.printf("[MODE] Switched to %s\n", getModeText(controlMode));
  }
  prevSelect = curSelect;
  prevStart = curStart;

  // Mode + Battery status in header
  tft.setTextColor(TFT_WHITE, TFT_DARKGREEN);
  tft.setTextDatum(MR_DATUM);
  tft.setTextPadding(105);
  String hdrStr = String(getModeText(controlMode)) + " BAT:" + getBatteryText(Ps3.data.status.battery);
  tft.drawString(hdrStr, 234, 11, 1);

  // Analog sticks (left & right boxes)
  int8_t lx = Ps3.data.analog.stick.lx;
  int8_t ly = Ps3.data.analog.stick.ly;
  int8_t rx = Ps3.data.analog.stick.rx;
  int8_t ry = Ps3.data.analog.stick.ry;

  drawStickBox(10, 30, 56, lx, ly, "L-STICK");
  drawStickBox(76, 30, 56, rx, ry, "R-STICK");

  // Numeric stick + trigger readouts on the right side
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextPadding(96);

  char buf[24];
  snprintf(buf, sizeof(buf), "L:%4d,%4d", lx, ly);
  tft.drawString(buf, 142, 32, 1);

  snprintf(buf, sizeof(buf), "R:%4d,%4d", rx, ry);
  tft.drawString(buf, 142, 46, 1);

  uint8_t l2 = Ps3.data.analog.button.l2;
  uint8_t r2 = Ps3.data.analog.button.r2;
  snprintf(buf, sizeof(buf), "L2:%3d R2:%3d", l2, r2);
  tft.drawString(buf, 142, 64, 1);

  // Simple L2 / R2 analog bars
  int l2Bar = map(l2, 0, 255, 0, 88);
  int r2Bar = map(r2, 0, 255, 0, 88);
  tft.drawRect(142, 76, 90, 6, TFT_DARKGREY);
  tft.fillRect(143, 77, l2Bar, 4, TFT_ORANGE);
  tft.fillRect(143 + l2Bar, 77, 88 - l2Bar, 4, TFT_BLACK);

  tft.drawRect(142, 85, 90, 6, TFT_DARKGREY);
  tft.fillRect(143, 86, r2Bar, 4, TFT_ORANGE);
  tft.fillRect(143 + r2Bar, 86, 88 - r2Bar, 4, TFT_BLACK);

  // Active buttons list along the bottom
  String btns = "";
  if (Ps3.data.button.cross)    btns += "X ";
  if (Ps3.data.button.circle)   btns += "O ";
  if (Ps3.data.button.square)   btns += "SQ ";
  if (Ps3.data.button.triangle) btns += "TR ";
  if (Ps3.data.button.up)       btns += "UP ";
  if (Ps3.data.button.down)     btns += "DN ";
  if (Ps3.data.button.left)     btns += "LT ";
  if (Ps3.data.button.right)    btns += "RT ";
  if (Ps3.data.button.l1)       btns += "L1 ";
  if (Ps3.data.button.r1)       btns += "R1 ";
  if (Ps3.data.button.l3)       btns += "L3 ";
  if (Ps3.data.button.r3)       btns += "R3 ";
  if (Ps3.data.button.select)   btns += "SEL ";
  if (Ps3.data.button.start)    btns += "STA ";
  if (Ps3.data.button.ps)       btns += "PS ";
  if (btns.length() == 0)       btns = "None";

  tft.drawFastHLine(0, 105, 240, TFT_DARKGREY);
  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.setTextPadding(230);
  tft.drawString("BTN: " + btns, 8, 113, 2);
}

void gapLog(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param) {
  if (event == ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT) {
    uint8_t *a = param->acl_conn_cmpl_stat.bda;
    Serial.printf("ACL connect %02X:%02X:%02X:%02X:%02X:%02X status=0x%X\n",
                  a[0], a[1], a[2], a[3], a[4], a[5],
                  param->acl_conn_cmpl_stat.stat);
  } else if (event == ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT) {
    Serial.printf("ACL disconnect reason=0x%X\n",
                  param->acl_disconn_cmpl_stat.reason);
  } else {
    Serial.printf("GAP event %d\n", (int)event);
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n========================================");
  Serial.println("Omnibot T-Display Firmware v" FW_VERSION);

  tft.init();
  tft.setRotation(1); // Landscape (240x135)

  // Read factory Bluetooth MAC before applying any NVS override
  uint8_t factoryMac[6];
  if (esp_read_mac(factoryMac, ESP_MAC_BT) == ESP_OK) {
    factoryBtMacStr = formatMacBytes(factoryMac);
  }

  // Load saved custom BT MAC (if set previously over Serial)
  Preferences prefs;
  if (prefs.begin(PREF_NAMESPACE, true)) {
    savedCustomMacStr = prefs.getString(PREF_KEY_BT_MAC, "");
    prefs.end();
  }

  Ps3.attach(notify);
  Ps3.attachOnConnect(onConnect);
  Ps3.attachOnDisconnect(onDisconnect);

  if (savedCustomMacStr.length() > 0) {
    uint8_t customMac[6];
    if (parseMacString(savedCustomMacStr, customMac)) {
      savedCustomMacStr = formatMacBytes(customMac);
      esp_err_t err = esp_iface_mac_addr_set(customMac, ESP_MAC_BT);
      if (err == ESP_OK) {
        usingCustomMac = true;
        Serial.printf("[MAC] Applied custom BT MAC from NVS: %s\n", savedCustomMacStr.c_str());
        Ps3.begin();
      } else if (err == ESP_ERR_NOT_SUPPORTED) {
        Serial.printf("[MAC] esp_iface_mac_addr_set unsupported; trying Ps3.begin(%s)\n",
                      savedCustomMacStr.c_str());
        usingCustomMac = true;
        Ps3.begin(savedCustomMacStr.c_str());
      } else {
        macApplyError = String(esp_err_to_name(err));
        Serial.printf("[MAC] ERROR setting custom BT MAC %s: %s (using factory MAC)\n",
                      savedCustomMacStr.c_str(), macApplyError.c_str());
        if (err == ESP_ERR_INVALID_ARG && (customMac[0] & 0x01)) {
          Serial.println("[MAC] Note: ESP-IDF requires a unicast MAC (first byte must be even).");
        }
        Ps3.begin();
      }
    } else {
      Serial.printf("[MAC] Ignoring invalid saved MAC in NVS: '%s'\n", savedCustomMacStr.c_str());
      savedCustomMacStr = "";
      Ps3.begin();
    }
  } else {
    Ps3.begin();
  }

  esp_bt_gap_register_callback(gapLog);

  activeBtMacStr = Ps3.getAddress();
  activeBtMacStr.toUpperCase();

  if (usingCustomMac && activeBtMacStr != savedCustomMacStr) {
    Serial.printf("[MAC] WARNING: Requested %s but active BT MAC is %s\n",
                  savedCustomMacStr.c_str(), activeBtMacStr.c_str());
    usingCustomMac = false;
    macApplyError = "MAC not applied";
  }

  printMacStatus();
  printSerialHelp();
  Serial.println("Ready. Press the PS button on your controller.");

  drawWaitingScreen();
}

void loop() {
  handleSerialInput();

  if (stateChanged) {
    stateChanged = false;
    if (isConnected) {
      drawConnectedLayout();
      dataUpdated = true;
    } else {
      drawWaitingScreen();
    }
  }

  if (isConnected && dataUpdated && (millis() - lastDraw >= DRAW_INTERVAL_MS)) {
    dataUpdated = false;
    lastDraw = millis();
    updateControllerData();
  }
}
