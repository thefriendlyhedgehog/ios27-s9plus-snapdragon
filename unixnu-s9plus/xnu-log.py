#!/usr/bin/env python3
"""XNU's console from a pmsg-ramoops-0 read in Lineage, after a UniXNU boot.

The pmsg area holds two logs in RtLogDxe's layout (each 1 KiB block twice; the second
copy survives a reset): RtLogDxe's firmware log in the first 64 KiB, and from 64 KiB the
one patches/xnu/s9-pmsg-console.patch writes: "S9XNULOG", bytes written, capacity, then
the text, whose first 16 KiB stay and whose rest is a ring.

Usage: xnu-log.py pmsg-ramoops-0 [firmware.txt] > xnu.txt
"""
import struct
import sys

LOG_START = 0x10000
HEADER = 16
KEEP = 0x4000

d = open(sys.argv[1], 'rb').read()
log = bytearray()
for off in range(1012 + 1024, len(d), 2048):
    log += d[off:off + 1024]

if len(sys.argv) > 2:
    # The firmware log ends before 0xF000, where Sdm845Thermal.cpp's black box starts (box-decode.py)
    open(sys.argv[2], 'wb').write(bytes(log[:0xF000]).rstrip(b'\0'))

head = bytes(log[LOG_START:LOG_START + HEADER])
# DRAM decays across the phone's reset (worse when it's warm), so the header can come back with flipped bits
# (m3-check2: "S9HNULOG"). Take the magic within a few bits, and a capacity that doesn't fit as the patch's.
MAGIC, CAPACITY = b'S9XNULOG', 64496
flips = sum(bin(a ^ b).count('1') for a, b in zip(head[:8], MAGIC)) if len(head) == HEADER else 99
if flips > 6:
    sys.exit('no XNU log in this pmsg (XNU never reached s9_pmsg_init, or the boot was not UniXNU)')
total, cap = struct.unpack('<II', head[8:16])
if flips or cap != CAPACITY:
    print(f'[header damaged: {flips} bits off in the magic, capacity read {cap}]', file=sys.stderr)
    cap = CAPACITY
data = bytes(log[LOG_START + HEADER:LOG_START + HEADER + cap])
if total <= cap:
    text = data[:total]
else:
    at = KEEP + (total - KEEP) % (cap - KEEP)
    text = data[:KEEP] + b'\n[... %d bytes lost to the ring ...]\n' % (total - cap) + data[at:] + data[KEEP:at]
sys.stdout.buffer.write(text)
if not text.endswith(b'\n'):
    sys.stdout.buffer.write(b'\n')
print(f'[{total} bytes written, ring capacity {cap}]', file=sys.stderr)
