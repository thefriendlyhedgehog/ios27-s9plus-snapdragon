#!/usr/bin/env python3
"""Join a Qualcomm firmware image split into .mdt and .bNN files (as Android
keeps it) into the single .mbn file mainline Linux loads.

  pil-squash.py a630_zap.mdt a630_zap.mbn

The .mdt holds the ELF header and program headers; segment N is in .bNN and
goes at its program header's file offset.
"""
import struct
import sys
from pathlib import Path


def main():
    mdt, out = Path(sys.argv[1]), Path(sys.argv[2])
    head = mdt.read_bytes()
    if head[:4] != b"\x7fELF":
        sys.exit(f"{mdt}: not an ELF file")
    if head[4] == 1:
        phoff, phentsize, phnum = struct.unpack_from("<I", head, 28)[0], *struct.unpack_from("<HH", head, 42)
        fmt = "<IIIIIIII"  # type offset vaddr paddr filesz memsz flags align
    else:
        phoff, phentsize, phnum = struct.unpack_from("<Q", head, 32)[0], *struct.unpack_from("<HH", head, 54)
        fmt = "<IIQQQQQQ"  # type flags offset vaddr paddr filesz memsz align
    image = bytearray()
    for i in range(phnum):
        f = struct.unpack_from(fmt, head, phoff + i * phentsize)
        offset, paddr, filesz = (f[1], f[3], f[4]) if head[4] == 1 else (f[2], f[4], f[5])
        print(f"segment {i}: offset {offset:#x} paddr {paddr:#x} size {filesz:#x}")
        if not filesz:
            continue
        seg = mdt.with_suffix(f".b{i:02d}")
        # The .mdt has the headers and hash segment back to back, not at their
        # file offsets, so only segment 0 (the headers) can come from it
        data = seg.read_bytes() if seg.exists() or i else head[:filesz]
        if len(data) != filesz:
            sys.exit(f"{seg}: {len(data)} bytes, the header says {filesz}")
        image.extend(b"\0" * max(0, offset + filesz - len(image)))
        image[offset:offset + filesz] = data
    out.write_bytes(image)
    print(f"{out}: {len(image)} bytes")


if __name__ == "__main__":
    main()
