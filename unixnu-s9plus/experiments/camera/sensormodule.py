#!/usr/bin/env python3
"""Read a Qualcomm sensor module file (com.qti.sensormodule.*.bin, "QTI Chromatix Header"): the sensor's control address, ID, power
order, picture sizes and register tables.

usage: sensormodule.py FILE [OUT.h]     a summary; with OUT.h also the tables as C, for the camera driver

The file comes from the phone's own vendor partition (/vendor/lib/camera; HANDOFF-ios27-usable.md, "Cameras"). It and OUT.h are the
vendor's data: they stay in out/, never in git.
"""
import re
import struct
import sys

b = open(sys.argv[1], 'rb').read()
index, index_size = struct.unpack_from('<2I', b, 0xa4)
data, _ = struct.unpack_from('<2I', b, 0xb0)
nodes = {}
for i in range(index_size // 64):
    e = index + i * 64
    ident, name = struct.unpack_from('<I32s', b, e)
    offset, size = struct.unpack_from('<2I', b, e + 56)
    nodes[ident] = (name.split(b'\0')[0].decode('latin1'), b[data + offset:data + offset + size])


def words(blob):
    return struct.unpack(f'<{len(blob) // 4}I', blob[:len(blob) // 4 * 4])


def table(blob):
    """regSetting: 34-byte entries: 2 bytes, register, data count and node, address and data widths, operation, delay count and node"""
    out = []
    for i in range(0, len(blob) - 33, 34):
        reg, count, node, awidth, dwidth, op, dcount, dnode = struct.unpack_from('<8I', blob, i + 2)
        if op not in (0, 1):
            return None   # not plain writes (an EEPROM's read sequence)
        values = words(nodes[node][1])[:count]
        delay = words(nodes[dnode][1])[0] if dcount and len(nodes[dnode][1]) >= 4 else 0
        # operation 1: all to one register, Samsung's data port 0x6f12, behind which the sensor counts up by itself
        out += [(reg if op else reg + k, v, dwidth, delay if k == count - 1 else 0) for k, v in enumerate(values)]
    return out


driver = words(next(v for n, v in nodes.values() if n == 'sensorDriverData'))
print(f'sensor {nodes[driver[4]][1].split(bytes(1))[0].decode()}: control address {driver[5]:#x}, ID register {driver[8]:#x} = {driver[9]:#x}')
KINDS = {0: 'clock', 1: 'vana', 2: 'vdig', 3: 'vio', 4: 'vaf', 0x10: 'custom1', 0x11: 'reset'}
for n, v in nodes.values():
    if n == 'powerSetting' and len(v) >= 12:
        w = words(v)
        print('  power:', ', '.join(f'{KINDS.get(w[i], w[i])} {w[i + 1]} ({w[i + 2]} ms)' for i in range(0, len(w) - 2, 3)))
order = list(nodes.items())
tables = {}
roles = {}
sizes = [words(v) for n, v in nodes.values() if n == 'streamConfiguration']
k = -1
for ident, (n, v) in order:
    if n == 'streamConfiguration':
        k += 1
    if n == 'regSetting' or n.endswith('Settings') or n.endswith('Setting') and n != 'powerSetting':
        t = table(v)
        if t is None:
            print(f'  {n}_{ident}: not plain writes, left out')
            continue
        w = sizes[k] if 0 <= k < len(sizes) else None
        # the file's order: a table per size, then stream on and off, group hold on and off, and further on the start table
        after = sum(1 for x in tables if x.startswith('regSetting'))
        role = None
        if n == 'regSetting' and after >= len(sizes):
            role = {0: 'stream_on', 1: 'stream_off', 2: 'hold_on', 3: 'hold_off', 4: 'start'}.get(after - len(sizes))
        elif n == 'regSetting' and w:
            role = f'mode{after}_{w[4]}x{w[5]}'
        label = f'{n}_{ident}'
        tables[label] = t
        if role:
            roles[role] = t
        extra = f' {w[4]}x{w[5]} RAW{w[6]}' if n == 'regSetting' and w else ''
        print(f'  {label}: {len(t)} writes{extra}; first {[(hex(r), hex(x)) for r, x, _, _ in t[:3]]}')
print('  as C:', ', '.join(roles))
print('  others:', sorted({n for n, v in nodes.values() if n not in ('registerData', 'delayUs', 'regSetting')}))
if len(sys.argv) > 2:
    with open(sys.argv[2], 'w') as f:
        f.write('// made by experiments/camera/sensormodule.py from the phone\'s own vendor file: not for git\n')
        f.write('#ifndef S9CAM_REG\n#define S9CAM_REG\nstruct s9cam_reg { unsigned short reg, value; unsigned char bytes; unsigned short delay_us; };\n#endif\n')
        prefix = re.sub(r'\W', '', sys.argv[2].rsplit('/', 1)[-1].split('.')[0])   # imx320.h: cam_imx320_start and so on
        for name, t in roles.items():
            f.write(f'static const struct s9cam_reg cam_{prefix}_{name}[] = {{\n')
            f.write(''.join(f'\t{{ {r:#06x}, {v:#x}, {w}, {d} }},\n' for r, v, w, d in t) + '};\n')
