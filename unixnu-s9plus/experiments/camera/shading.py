# shading.py TUNED.bin: the lens shading tables (lsc34) in one of Samsung's camera tuning files (/vendor/lib/camera, never in git), and the round curve
# 1 + a d + b d^2 + c d^3 that s9raw.c's `curves` hold (d: squared distance from the middle, 1 at the corner), fitted to green
import struct, sys
import numpy as np
np.set_printoptions(linewidth=170, precision=2, suppress=True)
d = open(sys.argv[1], 'rb').read()
i, s = struct.unpack_from('<2I', d, 0xa4); data = struct.unpack_from('<I', d, 0xb0)[0]
y, x = np.mgrid[0:13, 0:17]; dd = (((x - 8) / 8 * 4) ** 2 + ((y - 6) / 6 * 3) ** 2) / 25
seen, bad = {}, 0
for k in range(s // 64):
    e = i + k * 64; name = d[e + 4:e + 36].split(b'\0')[0]; o, z = struct.unpack_from('<2I', d, e + 56)
    if name != b'mod_lsc34_custom_awb1_data': continue
    for j in range(z // 3544):
        m = np.frombuffer(d[data + o + j * 3544:data + o + j * 3544 + 3544], '<f4'); best = None
        for off in (0, 1, 2):
            q = m[off:off + 884].reshape(4, 13, 17)
            if abs(q[:, 6, 8] - 1).max() < .1 and q.min() > .9: best = q
        if best is None: bad += 1; continue
        seen.setdefault(tuple(best.ravel().round(3)), []).append((k, j))
print(len(seen), 'different tables,', bad, 'unreadable')
A = np.stack([dd, dd ** 2, dd ** 3], -1).reshape(-1, 3); corner = lambda c: np.mean([c[0, 0], c[0, -1], c[-1, 0], c[-1, -1]])
for key, w in seen.items():
    m = np.array(key).reshape(4, 13, 17); g = (m[1] + m[2]) / 2; f = np.linalg.lstsq(A, (g - 1).ravel(), rcond=None)[0]; r = (A @ f + 1).reshape(13, 17) / g
    print(len(w), 'times; corners R %.2f G %.2f B %.2f' % (corner(m[0]), corner(g), corner(m[3])), 'curve', f, 'off by %.2f..%.2f' % (r.min(), r.max()), 'left/right %.2f top/bottom %.2f' % (g[6, 0] / g[6, -1], g[0, 8] / g[-1, 8]))
