#!/usr/bin/env python3
# Are board.toml's text_fixups for the shared cache in the phone's memory? The kernel only logs the first 16 it applies. Reads each place
# through debugserver on one of our own tools; writes nothing on the phone. Run by fixups.sh. Needs out/dsc-24B156 for the addresses.
import json, re, socket, struct, sys
CACHE = 0x180000000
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

import os
top = os.path.dirname(os.path.abspath(__file__)) + '/../../'
maps, n = {}, {'in': 0}
for name, off, old, put_ in re.findall(r'^    "(dyld_shared_cache_arm64e[.0-9]*),([0-9a-f]+),([0-9a-f]+),([0-9a-f]+)"', open(top + 'UniXNU-star2qlte/board.toml').read(), re.M):
    if name not in maps:
        h = open(top + 'out/dsc-24B156/' + name, 'rb').read(0x1000); mo, mc = struct.unpack_from('<II', h, 0x10)
        maps[name] = [struct.unpack_from('<QQQ', h, mo + 32 * i) for i in range(mc)]
    o = int(off, 16); va = next(a + o - f for a, s_, f in maps[name] if f <= o < f + s_)
    now = cmd('m%x,%x' % (va + slide, len(old) // 2))
    if now == put_: n['in'] += 1
    else: print(name[-3:], off, hex(va), 'NOT in:', "Apple's bytes" if now == old else now)
print(n['in'], 'in place')
s.send(b'$k#6b')
