#!/usr/bin/env python3
# s9-objc-torn-hit.patch on the phone: debugserver starts one of our own tools, stops it at its first instruction, and this gives it
# the registers objc_msgSend has when it jumps through a half-written method cache entry (x9 = x1 = selector, x17 = 0, x13 + 0x10 =
# the entry, pc = 0). The entry sits on the tool's stack and its "method" is the instruction the tool stopped at.
#   torn.py hit       the entry is whole: the tool must go on and exit 0
#   torn.py mismatch  the entry has another selector: the tool must get its exception (SIGSEGV / EXC_BAD_ACCESS)
#   torn.py empty     the entry has the selector and no method: the same exception (kern.s9_pac.objc_torn_lost counts this one and mismatch)
import re, socket, struct, sys
mode = sys.argv[1]
s = socket.create_connection(('127.0.0.1', 12345), 20); s.settimeout(40)
buf, ack = b'', True
def rd():
    global buf
    while True:
        i = buf.find(b'$'); j = buf.find(b'#', i + 1) if i >= 0 else -1
        if i >= 0 and j >= 0 and len(buf) >= j + 3:
            p = buf[i + 1:j]; buf = buf[j + 3:]
            if ack: s.send(b'+')
            return p.decode(errors='replace')
        x = s.recv(1 << 16)
        if not x: raise EOFError
        buf += x
def cmd(c):
    b = c.encode(); s.send(b'$' + b + b'#%02x' % (sum(b) & 255)); return rd()
s.send(b'+'); cmd('QStartNoAckMode'); ack = False; cmd('QThreadSuffixSupported')
stop = cmd('?'); tid = re.search(r'thread:([0-9a-f]+)', stop)[1]
le = lambda v: struct.pack('<Q', v).hex()
reg = lambda n: struct.unpack('<Q', bytes.fromhex(cmd('p%x;thread:%s;' % (n, tid))[:16]))[0]
def put(n, v):
    r = cmd('P%x=%s;thread:%s;' % (n, le(v), tid)); assert r == 'OK', (n, r)
pc, sp = reg(32), reg(31)
SEL = 0x20e7f4998
slot = (sp - 0x400) & ~15
entry = {'hit': (pc, SEL), 'mismatch': (pc, SEL + 1), 'empty': (0, SEL)}[mode]
r = cmd('M%x,10:%s' % (slot, le(entry[0]) + le(entry[1]))); assert r == 'OK', r
for n, v in ((1, SEL), (9, SEL), (17, 0), (13, slot - 0x10), (32, 0)): put(n, v)
print('set: pc', hex(reg(32)), 'x17', hex(reg(17)), 'x9 == x1', reg(9) == reg(1))
r = cmd('c')
while r[:1] == 'O': r = rd()
if r[:1] in 'WX': print('ended:', {'W': 'exit', 'X': 'signal'}[r[0]], int(r[1:3], 16))
else:
    m = re.search(r'metype:([0-9a-f]+)', r); print('stopped: signal', int(r[1:3], 16), 'exception type', m and m[1], 'pc', hex(reg(32)))
    s.send(b'$k#6b')
