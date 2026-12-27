#!/usr/bin/env python3
"""Read the render server's frames.trace (diag=1 boots, experiments/scroll/run.sh TRACE=1) and break its GPU time down by render pass.

  python3 -I passes.py out/logs/NAME.frames.trace [FROM_S TO_S]

Records are the plugin's TraceRec (UniXNU drivers/AdrenoMetal/NativeBridgeMetalFrontend.mm, 72 bytes). Type 7 is one Turnip render
pass (patches/mesa/turnip-gmem-mutable-swap.patch, tu_pass_rec): t0 CPU us when recorded, t1 seq, a width | height << 16,
b mode | colours << 8 | flags << 16 | swap << 24, c draws | format << 16, d kpx, t2/t3 GPU begin/end in us. Type 13 is the same
pass's fragment shader figures by seq: a instructions | texture fetches << 16, c waves | GPRs << 8 | samples << 16, cpu0 shader hash.

Type 13 also has, from turnip-pass-samples.patch on, t2 the fragments the pass drew and cpu1 its GMEM bins | colour outputs << 16 | (turnip-gmem-drop-unwritten.patch) the GMEM drop's outcome << 24.

Prints GPU busy per second (the sum of pass times; passes don't overlap on one GPU queue), then for the window FROM_S..TO_S
(seconds after the first pass; default the busiest 10 s) the passes grouped by size, mode and heaviest fragment shader, by GPU time.
"""
import collections
import struct
import sys

REC = struct.Struct('<IIQQQQIIIIIIII')
MODES = {0: 'gmem', 1: 'sys-auto', 2: 'sys'}


def main():
    data = open(sys.argv[1], 'rb').read()
    passes, detail, seen_types = {}, {}, collections.Counter()
    for off in range(0, len(data) - REC.size + 1, REC.size):
        typ, idx, t0, t1, t2, t3, a, b, c, d, tid, cpu0, cpu1, tid2 = REC.unpack_from(data, off)
        seen_types[typ] += 1
        if typ == 7:
            passes[t1] = dict(cpu=t0, seq=t1, w=a & 0xffff, h=a >> 16, mode=b & 0xff, colours=(b >> 8) & 0xff,
                              flags=(b >> 16) & 0xff, draws=c & 0xffff, fmt=c >> 16, kpx=d, gb=t2, ge=t3)
        elif typ == 13:
            detail[t1] = dict(instrs=a & 0xffff, tex=a >> 16, waves=c & 0xff, gprs=(c >> 8) & 0xff, samples=(c >> 16) & 0xff,
                              verts=tid, hash=cpu0, drawn=t2, bins=cpu1 & 0xffff, outputs=(cpu1 >> 16) & 0xff, drop=cpu1 >> 24)
    print(f'{len(data) // REC.size} records; types {dict(sorted(seen_types.items()))}; {len(passes)} passes')
    timed = [p for p in passes.values() if p['gb'] and p['ge'] >= p['gb']]
    if not timed:
        print('no pass has GPU times')
        return
    seqs = sorted(passes)
    gaps = sum(1 for x, y in zip(seqs, seqs[1:]) if y != x + 1)
    print(f'{len(timed)} with GPU times; seq {seqs[0]}..{seqs[-1]}, {seqs[-1] - seqs[0] + 1 - len(seqs)} missing in {gaps} gaps')
    base = min(p['gb'] for p in timed)
    per_s = collections.defaultdict(lambda: [0, 0])
    for p in timed:
        s = (p['gb'] - base) // 1000000
        per_s[s][0] += p['ge'] - p['gb']
        per_s[s][1] += 1
    print('second: GPU busy ms in passes, passes')
    print('  ' + '  '.join(f'{s}:{v[0] // 1000}/{v[1]}' for s, v in sorted(per_s.items())))
    if len(sys.argv) >= 4:
        lo, hi = float(sys.argv[2]), float(sys.argv[3])
    else:
        best = max(per_s, key=lambda s: sum(per_s.get(s + i, [0])[0] for i in range(10)))
        lo, hi = best, best + 10
    win = [p for p in timed if lo <= (p['gb'] - base) / 1e6 < hi]
    total = sum(p['ge'] - p['gb'] for p in win)
    print(f'\nwindow {lo:.0f}..{hi:.0f} s: {len(win)} passes, {total / 1000:.0f} ms of GPU time in passes')
    groups = collections.defaultdict(lambda: [0, 0, 0, 0, None, None, 0])
    for p in win:
        dd = detail.get(p['seq'], {})
        key = (p['w'], p['h'], MODES.get(p['mode'], p['mode']), p['fmt'], dd.get('hash', 0))
        g = groups[key]
        g[0] += p['ge'] - p['gb']
        g[1] += 1
        g[2] += p['draws']
        g[3] += p['kpx']
        g[4] = dd
        g[5] = p['flags']
        g[6] += dd.get('drawn', 0)
    print(' GPU ms   share  passes  us/pass  draws/pass  kpx/pass  Mfrag/pass  Gfrag/s  bins outs  size       mode      fmt  flags  fs instrs/tex/gprs  hash')
    for key, g in sorted(groups.items(), key=lambda kv: -kv[1][0])[:30]:
        w, h, mode, fmt, hsh = key
        dd = g[4] or {}
        frag = g[6] / g[1] / 1e6
        print(f'{g[0] / 1000:7.1f}  {100 * g[0] / total:5.1f}%  {g[1]:6}  {g[0] / g[1]:7.0f}  {g[2] / g[1]:10.1f}  {g[3] / g[1]:8.0f}  '
              f'{frag:10.2f}  {g[6] / max(g[0], 1) / 1e3:7.2f}  {dd.get("bins", 0):4} {dd.get("outputs", 0):4}  '
              f'{w:4}x{h:<5}  {mode:8}  {fmt:3}  {g[5]:5}  {dd.get("instrs", "-")}/{dd.get("tex", "-")}/{dd.get("gprs", "-")}  {hsh:08x}')
    sizes = collections.defaultdict(lambda: [0, 0])
    for p in win:
        k = 'full screen' if p['w'] * p['h'] >= 700 * 1400 else 'smaller'
        sizes[k][0] += p['ge'] - p['gb']
        sizes[k][1] += 1
    print('\n' + ', '.join(f'{k}: {v[0] / 1000:.0f} ms in {v[1]} passes' for k, v in sizes.items()))
    why = collections.Counter()
    for p in win:
        if p['w'] * p['h'] >= 700 * 1400 and p['mode'] == 0:
            why[detail.get(p['seq'], {}).get('drop', -1)] += 1
    if any(k > 0 for k in why):
        print('GMEM drop outcome of the full-screen GMEM passes: ' + ', '.join(f'{drop_name(k)} {n}' for k, n in why.most_common()))
    small = collections.Counter()
    for p in win:
        if p['w'] * p['h'] < 700 * 1400 and p['mode'] == 0:
            small[(detail.get(p['seq'], {}).get('drop', -1), f"{p['w']}x{p['h']}")] += 1
    dropped = [(k, n) for k, n in small.most_common() if drop_name(k[0]).startswith('DROPPED')]
    if dropped:
        print('smaller GMEM passes that dropped: ' + ', '.join(f'{drop_name(k[0])} {k[1]} x{n}' for k, n in dropped[:12]))


def drop_name(v):
    """tu_gmem_drop_unwritten's outcome byte (turnip-gmem-drop-unwritten.patch)."""
    if v < 0:
        return 'no record'
    if v & 0x80:
        bits = ['clear', 'input descriptors', 'unnoted MRT', 'no subpass', 'attachment>=64', 'small pass']
        return 'blocked(' + '+'.join(b for i, b in enumerate(bits) if v & (1 << i)) + ')'
    if v & 0x40:
        bits = ['not in GMEM', 'loaded', 'stored', 'cleared', 'written', 'resolved']
        return 'nothing to drop(last colour: ' + ('+'.join(b for i, b in enumerate(bits) if v & (1 << i)) or 'droppable?') + ')'
    return {0: 'not run', 1: 'no pass', 2: 'subpasses', 3: 'FDM', 4: 'dynamic pass', 5: 'attachments', 6: 'no tiling',
            7: 'subpass', 8: 'custom resolve', 9: 'resolve', 10: 'align', 11: 'no gain', 12: 'offset moved',
            13: 'tiling impossible', 14: 'DROPPED', 15: 'DROPPED(reads inputs)',
            16: 'PREDICTED drop', 17: 'prediction failed (sysmem)'}.get(v, str(v))


if __name__ == '__main__':
    main()
