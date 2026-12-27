#!/usr/bin/env python3
# How long a Swift concurrency wait lasts on the running iOS 27.2.1 (24B156). libswift_Concurrency turns a deadline (nanoseconds of uptime)
# into ticks of the phone's counter with Apple's constant 24 MHz; this phone's counter runs at 19.2 MHz. debugserver starts one of our own
# tools, and this steps it through that conversion in the shared cache (its instructions as the phone has them in memory) and reads
# the ticks that come out. Nothing is written on the phone. Run by swift-sleep.sh.
import json, re, socket, struct, sys
CACHE, SPLIT, BACK, HZ = 0x180000000, 0x181beec9c, 0x181beeba8, 19200000
s = socket.create_connection(('127.0.0.1', 12345), 20); s.settimeout(40)
buf, ack = b'', True
def rd():
    global buf
    while True:
        i = buf.find(b'$'); j = buf.find(b'#', i + 1) if i >= 0 else -1
        if i >= 0 and j >= 0 and len(buf) >= j + 3:
            p = buf[i + 1:j]; buf = buf[j + 3:]
            if ack: s.send(b'+')
            return p
        x = s.recv(1 << 16)
        if not x: raise EOFError
        buf += x
def cmd(c):
    b = c.encode(); out = bytearray()
    for x in b:                                   # '}' '#' '$' '*' are escaped in the protocol
        out += bytes([0x7d, x ^ 0x20]) if x in b'}#$*' else bytes([x])
    s.send(b'$' + out + b'#%02x' % (sum(out) & 255)); return rd().decode('latin1')
s.send(b'+'); cmd('QStartNoAckMode'); ack = False; cmd('QThreadSuffixSupported')
tid = re.search(r'thread:([0-9a-f]+)', cmd('?'))[1]
def reg(n): return struct.unpack('<Q', bytes.fromhex(cmd('p%x;thread:%s;' % (n, tid))[:16]))[0]
def put(n, v):
    r = cmd('P%x=%s;thread:%s;' % (n, struct.pack('<Q', v).hex(), tid)); assert r == 'OK', (n, r)
def mem(a, n): return bytes.fromhex(cmd('m%x,%x' % (a, n)))
# The tool is stopped at dyld's first instruction, before the shared cache is mapped, with its own Mach header's address on the stack:
# go on to its main (LC_MAIN).
mh = struct.unpack('<Q', mem(reg(31), 8))[0]; at = mh + 32; main = None
for _ in range(struct.unpack('<I', mem(mh + 16, 4))[0]):
    kind, size = struct.unpack('<II', mem(at, 8))
    if kind == 0x80000028: main = mh + struct.unpack('<Q', mem(at + 8, 8))[0]
    at += size
r = cmd('Z0,%x,4' % main); assert r == 'OK', r
r = cmd('c')
while r[:1] == 'O': r = rd().decode('latin1')
assert r[:1] == 'T' and reg(32) == main, r[:80]
tid = re.search(r'thread:([0-9a-f]+)', r)[1]; cmd('z0,%x,4' % main)
info = cmd('jGetSharedCacheInfo:{}')
m = re.search(r'"shared_cache_base_address":(\d+)', info)
if not m: sys.exit('no shared cache address: %r' % info[:120])
slide = int(m[1]) - CACHE
code = cmd('m%x,4' % (slide + SPLIT + 8))
print('conversion in memory:', {'a3060054': "Apple's (24 MHz)", '35000014': 'the fix (19.2 MHz)'}.get(code, 'unknown ' + code))
bad = 0
for name, up in (('10 minutes', 600), ('1 hour', 3600), ('1 day', 86400), ('30 days', 2592000)):
    want = (up + 1) * 10**9
    put(8, want); put(21, 0); put(32, slide + SPLIT)
    for _ in range(24):
        r = cmd('vCont;s:%s' % tid)
        while r[:1] == 'O': r = rd().decode('latin1')
        assert r[:1] == 'T', r[:80]
        if reg(32) == slide + BACK: break
    else: sys.exit('the code did not come back where expected')
    wait = reg(21) / HZ - up
    bad += not 1 <= wait < 1.001
    print('up for %-10s a wait of 1 s ends after %.6f s' % (name + ':', wait))
s.send(b'$k#6b')
print('right' if not bad else 'WRONG')
