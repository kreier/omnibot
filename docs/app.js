(() => {
  const themeToggleBtn = document.getElementById("themeToggle");
  const macInput = document.getElementById("macInput");
  const cliCmdEl = document.getElementById("cliCommand");
  const logEl = document.getElementById("ds3Log");
  const serialBanner = document.getElementById("serialSupportBanner");
  const binaryCheckEl = document.getElementById("binaryCheck");

  const btnWebUsbRead = document.getElementById("btnWebUsbRead");
  const btnWebUsbWrite = document.getElementById("btnWebUsbWrite");
  const btnWebHidRead = document.getElementById("btnWebHidRead");
  const btnWebHidWrite = document.getElementById("btnWebHidWrite");
  const chkAllUsb = document.getElementById("chkAllUsb");

  const btnToggleLog = document.getElementById("btnToggleLog");
  const btnClearLog = document.getElementById("btnClearLog");

  const READY_MSG = "Ready. Connect a controller via USB and choose a tool above.\n";

  function applyTheme(theme) {
    document.documentElement.setAttribute("data-theme", theme);
    if (themeToggleBtn) {
      const isLight = theme === "light";
      themeToggleBtn.textContent = isLight ? "Dark mode" : "Light mode";
      themeToggleBtn.setAttribute("aria-pressed", String(isLight));
    }
    try {
      localStorage.setItem("omnibot-theme", theme);
    } catch (_) {}
  }

  const initialTheme =
    document.documentElement.getAttribute("data-theme") ||
    (window.matchMedia && window.matchMedia("(prefers-color-scheme: light)").matches ? "light" : "dark");
  applyTheme(initialTheme);

  if (themeToggleBtn) {
    themeToggleBtn.addEventListener("click", () => {
      const current = document.documentElement.getAttribute("data-theme") === "light" ? "light" : "dark";
      applyTheme(current === "light" ? "dark" : "light");
    });
  }

  if (btnToggleLog) {
    btnToggleLog.addEventListener("click", () => {
      const expanded = logEl.classList.toggle("expanded");
      if (!expanded) {
        logEl.style.height = "";
      }
      btnToggleLog.textContent = expanded ? "Collapse" : "Expand";
      btnToggleLog.setAttribute("aria-expanded", String(expanded));
    });
  }

  if (btnClearLog) {
    btnClearLog.addEventListener("click", () => {
      logEl.textContent = READY_MSG;
    });
  }

  function log(msg) {
    const ts = new Date().toLocaleTimeString();
    logEl.textContent += `[${ts}] ${msg}\n`;
    logEl.scrollTop = logEl.scrollHeight;
  }

  function parseMac(raw) {
    const cleaned = raw.trim().replace(/[:\-\s]/g, "");
    if (!/^[0-9a-fA-F]{12}$/.test(cleaned)) {
      return null;
    }
    const bytes = new Uint8Array(6);
    for (let i = 0; i < 6; i++) {
      bytes[i] = parseInt(cleaned.slice(i * 2, i * 2 + 2), 16);
    }
    return bytes;
  }

  function formatMac(bytes) {
    return Array.from(bytes)
      .map((b) => b.toString(16).padStart(2, "0").toUpperCase())
      .join(":");
  }

  function formatHex(bytes) {
    return Array.from(bytes)
      .map((b) => b.toString(16).padStart(2, "0").toUpperCase())
      .join(":");
  }

  function extractF2Mac(bytes) {
    if (bytes.length >= 11 && bytes[0] === 0xf2 && bytes[1] === 0x01 && bytes[2] === 0xff) {
      return bytes.slice(5, 11);
    }
    if (bytes.length >= 10) {
      return bytes.slice(4, 10);
    }
    return null;
  }

  function extractF5Mac(bytes) {
    if (bytes.length >= 9 && bytes[0] === 0xf5 && bytes[1] === 0x01 && bytes[2] === 0x00) {
      return bytes.slice(3, 9);
    }
    if (bytes.length >= 8) {
      return bytes.slice(2, 8);
    }
    return null;
  }

  function updateCliCommand() {
    const parsed = parseMac(macInput.value);
    const mac = parsed ? formatMac(parsed) : "XX:XX:XX:XX:XX:XX";
    cliCmdEl.textContent = `sudo python3 ds3write.py ${mac}`;
  }

  macInput.addEventListener("input", updateCliCommand);
  updateCliCommand();

  // Check Web Serial availability for ESP Web Tools
  if (!("serial" in navigator)) {
    serialBanner.hidden = false;
  }

  // Check if compiled firmware artifacts are hosted alongside this page
  fetch("firmware/firmware.bin", { method: "HEAD" })
    .then((res) => {
      if (res.ok) {
        binaryCheckEl.textContent = "Compiled v0.1.1 firmware binaries detected and ready to flash.";
        binaryCheckEl.className = "notice info";
      } else {
        binaryCheckEl.textContent =
          "Firmware binaries are not in this local folder yet — they are compiled and attached automatically during the GitHub Actions Pages deploy.";
        binaryCheckEl.className = "notice";
      }
    })
    .catch(() => {
      binaryCheckEl.textContent =
        "Open this page over HTTPS (GitHub Pages) or a local HTTP server to enable Web Serial flashing.";
      binaryCheckEl.className = "notice";
    });

  // WebUSB path for Xbox-mode DualShock 3 clones (045e:028e and variants)
  async function openCloneWebUsb() {
    if (!("usb" in navigator)) {
      throw new Error("WebUSB is not supported in this browser (use Chrome, Edge, or Opera).");
    }
    const filters =
      chkAllUsb && chkAllUsb.checked
        ? [{}]
        : [
            { vendorId: 0x045e, productId: 0x028e },
            { vendorId: 0x045e, productId: 0x028f },
            { vendorId: 0x2563 },
            { vendorId: 0x0079 },
            { vendorId: 0x0e8f }
          ];

    const device = await navigator.usb.requestDevice({ filters });
    const vid = device.vendorId.toString(16).padStart(4, "0");
    const pid = device.productId.toString(16).padStart(4, "0");
    log(`WebUSB selected: ${device.productName || "USB Device"} (${vid}:${pid})`);

    try {
      await device.open();
    } catch (err) {
      throw new Error(
        `open() failed (${err.message}). ` +
          "On Windows, WebUSB requires the WinUSB driver (Windows binds 'xusb22.sys' by default — use Zadig to bind WinUSB, " +
          "or skip programming the clone and set the T-Display's ESP32 BT MAC via Serial instead). " +
          "On Linux, check udev permissions or use 'sudo python3 ds3write.py'."
      );
    }

    if (device.configuration === null) {
      await device.selectConfiguration(1);
    }
    try {
      await device.claimInterface(0);
    } catch (err) {
      throw new Error(
        `claimInterface(0) failed (${err.message}). ` +
          "The OS kernel driver (Linux 'xpad', macOS gamepad driver, or Windows 'xusb22.sys') is holding interface 0. " +
          "On Linux run 'sudo modprobe -r xpad' (or use 'ds3write.py'); on Windows use Zadig (WinUSB); " +
          "or set the ESP32 BT MAC over Serial to match the clone's existing host MAC."
      );
    }
    return device;
  }

  async function webUsbGetReport(device, reportId) {
    const res = await device.controlTransferIn(
      {
        requestType: "class",
        recipient: "interface",
        request: 0x01, // HID GET_REPORT
        value: 0x0300 | reportId,
        index: 0
      },
      64
    );
    if (res.status !== "ok") {
      throw new Error(`GET_REPORT 0x${reportId.toString(16)} failed: ${res.status}`);
    }
    return new Uint8Array(res.data.buffer);
  }

  btnWebUsbRead.addEventListener("click", async () => {
    let device = null;
    try {
      device = await openCloneWebUsb();
      const f2 = await webUsbGetReport(device, 0xf2);
      const f5 = await webUsbGetReport(device, 0xf5);
      log(`WebUSB [0xF2] raw (${f2.length}B): ${formatHex(f2)}`);
      const ctrlMac = extractF2Mac(f2);
      if (ctrlMac) {
        log(`WebUSB [0xF2] Controller MAC: ${formatMac(ctrlMac)}`);
      }
      log(`WebUSB [0xF5] raw (${f5.length}B): ${formatHex(f5)}`);
      const hostMac = extractF5Mac(f5);
      if (hostMac) {
        log(`WebUSB [0xF5] Stored Host MAC: ${formatMac(hostMac)}`);
      }
    } catch (err) {
      log(`WebUSB Read Error: ${err.message}`);
    } finally {
      if (device && device.opened) {
        await device.close().catch(() => {});
      }
    }
  });

  btnWebUsbWrite.addEventListener("click", async () => {
    const mac = parseMac(macInput.value);
    if (!mac) {
      log("Invalid MAC address. Enter 6 hex bytes like 10:52:1C:66:50:7E.");
      return;
    }
    let device = null;
    try {
      device = await openCloneWebUsb();
      const before = await webUsbGetReport(device, 0xf5);
      const beforeMac = extractF5Mac(before);
      log(`WebUSB Host MAC before: ${beforeMac ? formatMac(beforeMac) : formatHex(before)}`);

      // Raw USB SET_REPORT (0x03F5) expects 8 bytes: [0x01, 0x00, mac0..mac5]
      const payload = new Uint8Array([0x01, 0x00, ...mac]);
      const out = await device.controlTransferOut(
        {
          requestType: "class",
          recipient: "interface",
          request: 0x09, // HID SET_REPORT
          value: 0x03f5,
          index: 0
        },
        payload
      );
      if (out.status !== "ok") {
        throw new Error(`SET_REPORT 0xF5 failed: ${out.status}`);
      }
      const after = await webUsbGetReport(device, 0xf5);
      const afterMac = extractF5Mac(after);
      const afterStr = afterMac ? formatMac(afterMac) : formatHex(after);
      const targetStr = formatMac(mac);
      log(`WebUSB Host MAC after : ${afterStr}`);
      if (afterStr === targetStr) {
        log(`Success: Clone DS3 host MAC verified as ${targetStr}. Unplug USB and press PS.`);
      } else {
        log(`Warning: Expected ${targetStr} but controller reported ${afterStr}.`);
      }
    } catch (err) {
      log(`WebUSB Write Error: ${err.message}`);
    } finally {
      if (device && device.opened) {
        await device.close().catch(() => {});
      }
    }
  });

  // WebHID path for original Sony DualShock 3 (054c:0268)
  async function openOriginalWebHid() {
    if (!("hid" in navigator)) {
      throw new Error("WebHID is not supported in this browser (use Chrome, Edge, or Opera).");
    }
    const devices = await navigator.hid.requestDevice({
      filters: [{ vendorId: 0x054c, productId: 0x0268 }]
    });
    if (!devices.length) {
      throw new Error("No Sony DualShock 3 device selected.");
    }
    const device = devices[0];
    if (!device.opened) {
      await device.open();
    }
    return device;
  }

  btnWebHidRead.addEventListener("click", async () => {
    let device = null;
    try {
      device = await openOriginalWebHid();
      const f2View = await device.receiveFeatureReport(0xf2);
      const f2 = new Uint8Array(f2View.buffer, f2View.byteOffset, f2View.byteLength);
      const f5View = await device.receiveFeatureReport(0xf5);
      const f5 = new Uint8Array(f5View.buffer, f5View.byteOffset, f5View.byteLength);

      log(`WebHID [0xF2] raw (${f2.length}B): ${formatHex(f2)}`);
      const ctrlMac = extractF2Mac(f2);
      if (ctrlMac) {
        log(`WebHID [0xF2] Controller MAC: ${formatMac(ctrlMac)}`);
      }
      log(`WebHID [0xF5] raw (${f5.length}B): ${formatHex(f5)}`);
      const hostMac = extractF5Mac(f5);
      if (hostMac) {
        log(`WebHID [0xF5] Stored Host MAC: ${formatMac(hostMac)}`);
      }
    } catch (err) {
      log(
        `WebHID Read Error: ${err.message}. Note: Some OS HID drivers block feature reports 0xF2/0xF5 if not declared in the HID descriptor.`
      );
    } finally {
      if (device && device.opened) {
        await device.close().catch(() => {});
      }
    }
  });

  btnWebHidWrite.addEventListener("click", async () => {
    const mac = parseMac(macInput.value);
    if (!mac) {
      log("Invalid MAC address. Enter 6 hex bytes like 10:52:1C:66:50:7E.");
      return;
    }
    let device = null;
    try {
      device = await openOriginalWebHid();
      const beforeView = await device.receiveFeatureReport(0xf5);
      const before = new Uint8Array(beforeView.buffer, beforeView.byteOffset, beforeView.byteLength);
      const beforeMac = extractF5Mac(before);
      if (beforeMac) {
        log(`WebHID Host MAC before: ${formatMac(beforeMac)}`);
      }

      // WebHID prepends reportId (0xF5) as byte 0 automatically, so pass 7 bytes:
      // [0x01, mac0..mac5] -> full 8-byte HID feature report [0xF5, 0x01, mac0..mac5]
      // (matches BlueZ sixaxis set_master_bdaddr).
      const payload = new Uint8Array([0x01, ...mac]);
      await device.sendFeatureReport(0xf5, payload);

      const f5View = await device.receiveFeatureReport(0xf5);
      const f5 = new Uint8Array(f5View.buffer, f5View.byteOffset, f5View.byteLength);
      log(`WebHID [0xF5] after write raw (${f5.length}B): ${formatHex(f5)}`);
      const afterMac = extractF5Mac(f5);
      const afterStr = afterMac ? formatMac(afterMac) : formatHex(f5);
      const targetStr = formatMac(mac);
      log(`WebHID [0xF5] Stored Host MAC: ${afterStr}`);
      if (afterStr === targetStr) {
        log(`Success: Original DS3 host MAC verified as ${targetStr}. Unplug USB and press PS.`);
      } else {
        log(`Warning: Expected ${targetStr} but controller reported ${afterStr}.`);
      }
    } catch (err) {
      log(
        `WebHID Write Error: ${err.message}. Use SixAxisPairTool/DsHidMini (Windows) or ds3write.py (Linux/macOS) if blocked by OS HID driver.`
      );
    } finally {
      if (device && device.opened) {
        await device.close().catch(() => {});
      }
    }
  });
})();
