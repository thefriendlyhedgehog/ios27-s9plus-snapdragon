#!/usr/bin/env python3
"""The Mac's side of UsbLink: wait for 1209:0001, then check its bulk echo.

UsbLink (star2qltePkg/Application/UsbLink) echoes what arrives on bulk OUT
0x01 back on bulk IN 0x81, up to 512 bytes at a time. This sends a few
payloads, reads each back, and says whether they match. Needs libusb
(Homebrew) and pyusb.

  usblink-echo.py [seconds to wait for the device, default 240]
"""
import os
import sys
import time

import usb.core
import usb.util

VID, PID = 0x1209, 0x0001
OUT, IN = 0x01, 0x81


def main():
    wait = float(sys.argv[1]) if len(sys.argv) > 1 else 240
    deadline = time.time() + wait
    dev = None
    while dev is None and time.time() < deadline:
        dev = usb.core.find(idVendor=VID, idProduct=PID)
        if dev is None:
            time.sleep(0.5)
    if dev is None:
        print(f"no {VID:04x}:{PID:04x} in {wait:.0f} s")
        return 1

    print(f"found {VID:04x}:{PID:04x} at bus {dev.bus} address {dev.address}, speed {dev.speed}")
    # The device needs a moment after SET_CONFIGURATION to queue its first receive
    time.sleep(0.5)
    usb.util.claim_interface(dev, 0)
    ok = 0
    sizes = [1, 13, 64, 511, 512, 100, 512, 7]
    for size in sizes:
        data = os.urandom(size)
        start = time.perf_counter()
        try:
            dev.write(OUT, data, timeout=2000)
            back = bytes(dev.read(IN, 512, timeout=2000))
        except usb.core.USBError as error:
            print(f"  {size:4d} bytes: {error}")
            continue
        ms = (time.perf_counter() - start) * 1000
        same = back == data
        ok += same
        print(f"  {size:4d} bytes: {'echoed' if same else f'got {len(back)} different bytes'} in {ms:.1f} ms")
    usb.util.release_interface(dev, 0)
    print(f"{ok}/{len(sizes)} echoed")
    return 0 if ok == len(sizes) else 1


if __name__ == "__main__":
    sys.exit(main())
