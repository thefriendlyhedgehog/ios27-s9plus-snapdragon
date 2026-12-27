#!/usr/bin/env python3
"""Decode IconServices .isdata files (the icon cache, systemgroup.com.apple.lsd.iconscache/Library/Caches/com.apple.IconsCache) into
PNGs named by pixel format, and print each header.   python3 -I isdata.py <cache dir> <png dir>
Header (icon10/icon12): 12 u32s: 9, pixel bytes, 0, scale, six floats (point sizes), the format word (0x200000 BGRA8,
0x400201 RGBA half float), 0; the pixels end the file, square, unpadded."""
import sys, os, struct, glob, zlib

def png(path, w, h, rgba):
    raw = b''.join(b'\0' + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))

def half(b):
    return struct.unpack('<e', b)[0]

def decode(path):
    d = open(path, 'rb').read()
    if len(d) < 48: return None
    w = struct.unpack('<12I', d[:48])
    nbytes = w[1]
    fmt = w[10]
    pix = d[len(d) - nbytes:] if nbytes and nbytes <= len(d) - 16 else d[48:]
    info = {'file': os.path.basename(path), 'size': len(d), 'hdr': ['%#x' % x for x in w], 'pixbytes': nbytes}
    # guess bytes per pixel from the format word, then square-ish dims
    for bpp in ((4, 8) if fmt == 0x20 else (8, 4)):
        n = len(pix) // bpp
        side = int(round(n ** 0.5))
        if side * side * bpp == len(pix):
            info.update(bpp=bpp, w=side, h=side)
            break
    else:
        info.update(bpp=None)
        return info, None
    s = info['w']
    out = bytearray(s * s * 4)
    for i in range(s * s):
        if info['bpp'] == 4:
            b, g, r, a = pix[4 * i:4 * i + 4]
        else:
            r, g, b, a = (max(0, min(255, int(half(pix[8 * i + 2 * k:8 * i + 2 * k + 2]) * 255 + 0.5))) for k in range(4))
        out[4 * i:4 * i + 4] = bytes((r, g, b, a))
    alpha = sum(out[3::4]) / (s * s * 255)
    info['alpha'] = round(alpha, 3)
    return info, (s, bytes(out))

if __name__ == '__main__':
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    for p in sorted(glob.glob(os.path.join(src, '**', '*.isdata'), recursive=True)):
        r = decode(p)
        if not r: continue
        info, img = r
        tag = 'f16' if info.get('bpp') == 8 else 'bgra' if info.get('bpp') == 4 else 'unk'
        print(tag, info)
        if img:
            s, px = img
            png(os.path.join(dst, '%s-%s.png' % (tag, info['file'][:12])), s, s, px)
