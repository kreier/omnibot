#!/usr/bin/env python3
"""Read Bluetooth MAC addresses from an original or clone DualShock 3 over USB.

Supports both:
  - Original Sony DualShock 3 / Sixaxis (054c:0268)
  - Xbox-mode DualShock 3 clones (045e:028e)
  - Any custom USB VID:PID via --vid / --pid

Requires PyUSB:
  Linux: sudo apt install python3-usb   (or: pip install pyusb)
  macOS: brew install libusb && pip install pyusb
"""

from __future__ import annotations

import argparse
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


def get_feature_report(dev, report_id: int) -> bytes:
    raw = dev.ctrl_transfer(0xA1, 0x01, 0x0300 | report_id, 0, 64, 1000)
    return bytes(raw)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Read controller and stored host Bluetooth MAC from a DualShock 3 over USB."
    )
    parser.add_argument("--vid", type=lambda x: int(x, 16), help="Custom USB Vendor ID in hex (e.g. 045e)")
    parser.add_argument("--pid", type=lambda x: int(x, 16), help="Custom USB Product ID in hex (e.g. 028e)")
    args = parser.parse_args()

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

    for rid in (0xF2, 0xF5):
        try:
            data = get_feature_report(dev, rid)
            print(f"Report 0x{rid:02X} raw ({len(data)} bytes): {data.hex(':').upper()}")
            if rid == 0xF2 and len(data) >= 10:
                print(f"  Controller BT MAC : {format_mac(data[4:10])}")
            elif rid == 0xF5 and len(data) >= 8:
                print(f"  Stored Host BT MAC: {format_mac(data[2:8])}")
        except usb.core.USBError as exc:
            print(f"Report 0x{rid:02X} error: {exc}", file=sys.stderr)
            return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
