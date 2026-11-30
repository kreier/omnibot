#!/usr/bin/env python3
"""Write a target host Bluetooth MAC address into an original or clone DualShock 3 over USB.

Supports both:
  - Original Sony DualShock 3 / Sixaxis (054c:0268)
  - Xbox-mode DualShock 3 clones (045e:028e)
  - Any custom USB VID:PID via --vid / --pid

Usage:
  sudo python3 ds3write.py 10:52:1C:66:50:7E

Requires PyUSB:
  Linux: sudo apt install python3-usb   (or: pip install pyusb)
  macOS: brew install libusb && pip install pyusb
"""

from __future__ import annotations

import argparse
import re
import sys

try:
    import usb.core
    import usb.util
except ImportError:
    raise SystemExit(
        "PyUSB is not installed.\n"
        "Install with: sudo apt install python3-usb  (or: pip install pyusb)"
    )

KNOWN_CONTROLLERS = [
    (0x054C, 0x0268, "Original Sony DualShock 3"),
    (0x045E, 0x028E, "Clone DualShock 3 (Xbox 360 mode)"),
]


def parse_mac(raw: str) -> bytes:
    cleaned = re.sub(r"[:\-\s]", "", raw.strip())
    if not re.fullmatch(r"[0-9a-fA-F]{12}", cleaned):
        raise ValueError(f"Invalid MAC address '{raw}'. Expected 6 hex bytes like 10:52:1C:66:50:7E.")
    return bytes.fromhex(cleaned)


def format_mac(data: bytes) -> str:
    return ":".join(f"{b:02X}" for b in data)


def find_controller(vid: int | None, pid: int | None):
    if vid is not None or pid is not None:
        kwargs = {}
        if vid is not None:
            kwargs["idVendor"] = vid
        if pid is not None:
            kwargs["idProduct"] = pid
        dev = usb.core.find(**kwargs)
        if dev is not None:
            return dev, f"Custom USB device ({dev.idVendor:04x}:{dev.idProduct:04x})"
        return None, None

    for v, p, label in KNOWN_CONTROLLERS:
        dev = usb.core.find(idVendor=v, idProduct=p)
        if dev is not None:
            return dev, f"{label} ({v:04x}:{p:04x})"
    return None, None


def detach_if_needed(dev) -> None:
    try:
        if dev.is_kernel_driver_active(0):
            dev.detach_kernel_driver(0)
    except (NotImplementedError, usb.core.USBError):
        pass


def read_host_mac(dev) -> bytes:
    raw = bytes(dev.ctrl_transfer(0xA1, 0x01, 0x03F5, 0, 64, 1000))
    if len(raw) < 8:
        raise RuntimeError(f"Unexpected 0xF5 report length ({len(raw)} bytes): {raw.hex(':')}")
    return raw[2:8]


def write_host_mac(dev, mac: bytes) -> None:
    payload = b"\x01\x00" + mac
    dev.ctrl_transfer(0x21, 0x09, 0x03F5, 0, payload, 1000)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Write target ESP32/host Bluetooth MAC into a DualShock 3 over USB."
    )
    parser.add_argument("mac", help="Target host Bluetooth MAC (e.g. 10:52:1C:66:50:7E)")
    parser.add_argument("--vid", type=lambda x: int(x, 16), help="Custom USB Vendor ID in hex (e.g. 045e)")
    parser.add_argument("--pid", type=lambda x: int(x, 16), help="Custom USB Product ID in hex (e.g. 028e)")
    args = parser.parse_args()

    try:
        target_mac = parse_mac(args.mac)
    except ValueError as exc:
        print(str(exc), file=sys.stderr)
        return 2

    dev, label = find_controller(args.vid, args.pid)
    if dev is None:
        print(
            "No DualShock 3 controller found (checked 054c:0268 and 045e:028e).\n"
            "Check the USB data cable, permissions (try sudo), or pass --vid / --pid.",
            file=sys.stderr,
        )
        return 1

    print(f"Found: {label}")
    detach_if_needed(dev)

    try:
        before = read_host_mac(dev)
        print(f"Host MAC before: {format_mac(before)}")
        write_host_mac(dev, target_mac)
        after = read_host_mac(dev)
        print(f"Host MAC after : {format_mac(after)}")
    except usb.core.USBError as exc:
        print(f"USB error: {exc}", file=sys.stderr)
        return 1

    if after != target_mac:
        print(
            f"WARNING: Read-back MAC ({format_mac(after)}) does not match requested ({format_mac(target_mac)}).",
            file=sys.stderr,
        )
        return 1

    print("Success! Unplug USB and press the PS button to connect.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
