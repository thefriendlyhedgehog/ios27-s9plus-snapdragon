#!/usr/bin/env python3
"""Minimal Android boot image v1 packer, laid out like the S9+'s stock boot.img.

Samsung's ABL on the S9+ loads a v1 header with base 0 (kernel @ 0x8000,
ramdisk @ 0x2000000, tags @ 0x1e00000), page size 4096. The "kernel" here is
gzipped U-Boot with the DTB appended, which is what ABL expects.
"""
import argparse
import hashlib
import struct

PAGE = 4096
KERNEL_ADDR = 0x00008000
RAMDISK_ADDR = 0x02000000
TAGS_ADDR = 0x01E00000
HEADER_V1_SIZE = 1648


def pad(data):
    return data + b"\0" * (-len(data) % PAGE)


def os_version(version, patch_level):
    """Pack os_version like mkbootimg: a.b.c in the top 21 bits, YYYY-MM below."""
    a, b, c = (int(x) for x in (version.split(".") + ["0", "0"])[:3])
    y, m = (int(x) for x in patch_level.split("-")[:2])
    return (a << 25) | (b << 18) | (c << 11) | ((y - 2000) << 4) | m


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--ramdisk", required=True)
    ap.add_argument("--cmdline", default="")
    ap.add_argument("--name", default="u-boot")
    # ABL reports these to Keymaster; they must match the OS U-Boot boots
    ap.add_argument("--os-version", default="0.0.0")
    ap.add_argument("--os-patch-level", default="2000-00")
    ap.add_argument("-o", "--output", required=True)
    args = ap.parse_args()

    kernel = open(args.kernel, "rb").read()
    ramdisk = open(args.ramdisk, "rb").read()

    sha = hashlib.sha1()
    for blob in (kernel, ramdisk, b""):
        sha.update(blob)
        sha.update(struct.pack("<I", len(blob)))
    sha.update(b"")  # recovery_dtbo (v1)
    sha.update(struct.pack("<I", 0))

    cmdline = args.cmdline.encode()
    hdr = b"ANDROID!"
    hdr += struct.pack(
        "<10I",
        len(kernel), KERNEL_ADDR,
        len(ramdisk), RAMDISK_ADDR,
        0, 0,           # second stage
        TAGS_ADDR,
        PAGE,
        1,              # header_version
        os_version(args.os_version, args.os_patch_level),
    )
    hdr += args.name.encode()[:15].ljust(16, b"\0")
    hdr += cmdline[:511].ljust(512, b"\0")
    hdr += sha.digest().ljust(32, b"\0")
    hdr += cmdline[511:].ljust(1024, b"\0")
    hdr += struct.pack("<IQI", 0, 0, HEADER_V1_SIZE)  # recovery_dtbo size/offset, header_size
    assert len(hdr) == HEADER_V1_SIZE, len(hdr)

    with open(args.output, "wb") as f:
        f.write(pad(hdr))
        f.write(pad(kernel))
        f.write(pad(ramdisk))


if __name__ == "__main__":
    main()
