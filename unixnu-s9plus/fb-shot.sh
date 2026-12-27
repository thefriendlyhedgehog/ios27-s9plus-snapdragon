#!/bin/bash
# A screenshot of the S9+'s panel while UniXNU's iOS runs, with no photo: s9shot on the phone reads the scanout buffer through
# sysctl debug.s9fb (Sdm845UfsProbe.cpp), over the debug shell, and this makes a PNG of it.
#
#   unixnu-s9plus/fb-shot.sh out/logs/<name>-<when>.png [STEP]     (STEP 1, 2 (default), 4 or 8; 2 is 720 x 1480, ~4 MB to read)
#
# Prints the picture's size, the display's frame count, the share of lit pixels and the box around them, so a log shows what was
# on the panel even without opening the PNG. "mixed" means a new frame landed during the read.
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
OUT=${1:?usage: fb-shot.sh OUT.png [STEP]}
STEP=${2:-2}
RAW=$(mktemp)
trap 'rm -f "$RAW"' EXIT
"$S/dev-ssh.sh" "/private/var/s9dev/bin/s9shot -s $STEP" > "$RAW"
python3 -I - "$RAW" "$OUT" <<'EOF'
import struct, sys, zlib
raw, out = sys.argv[1], sys.argv[2]
data = open(raw, 'rb').read()
nl = data.index(b'\n')
magic, w, h, step, f0, f1 = data[:nl].decode().split()
assert magic == 'S9SHOT1', magic
w, h, f0, f1 = int(w), int(h), int(f0), int(f1)
px = data[nl + 1:]
assert len(px) == w * h * 4, (len(px), w * h * 4)
rows, lit, x0, y0, x1, y1 = [], 0, w, h, -1, -1
for y in range(h):
    line = px[y * w * 4:(y + 1) * w * 4]
    rgb = bytearray(w * 3)
    rgb[0::3], rgb[1::3], rgb[2::3] = line[2::4], line[1::4], line[0::4]   # B, G, R, x -> R, G, B
    for x in range(w):
        if line[x * 4] | line[x * 4 + 1] | line[x * 4 + 2]:
            lit += 1
            x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
    rows.append(b'\0' + bytes(rgb))
def chunk(kind, body):
    return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + \
      chunk(b'IDAT', zlib.compress(b''.join(rows), 6)) + chunk(b'IEND', b'')
open(out, 'wb').write(png)
box = f'box {x0},{y0}-{x1},{y1}' if lit else 'nothing lit'
print(f'{out}: {w} x {h} (step {step}), frame {f1}{" (mixed: " + str(f0) + " -> " + str(f1) + ")" if f0 != f1 else ""}, '
      f'{100 * lit / (w * h):.1f}% lit, {box}')
EOF
