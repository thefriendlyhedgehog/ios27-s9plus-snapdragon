#!/usr/bin/env python3
"""Per-draw GPU times of the big render passes in a frames.trace (gpu bundle 0044 on, diag=1).

Usage: python3 -I draws.py out/logs/NAME.frames.trace [FRAGMENT_SHADER_HASH]

Type 23 (NativeBridgeMetalFrontend.mm, from Turnip's tu_draw_ring_read, turnip-draw-times.patch): one timed draw of a pass of a
million pixels or more. t1 the pass's seq (type 7), t2 the draw's GPU time in ns summed over all bins and the binning pass (Turnip
idles the GPU around it, so it ran alone), idx fs outputs | GPR << 8 | waves << 16, a index | timed << 8 | pass draws << 16, b
viewport x | y << 16, c viewport w | h << 16, d scissor x | y << 16, tid scissor w | h << 16, cpu0 fs hash, cpu1 vertices, tid2 fs
instructions | texture fetches << 16 | blend << 24.

Type 24 (gpu bundle 0046 on, turnip-draw-outputs.patch) follows each type 23: where the draw's colour goes. a the draw index, b misc,
c the FS's written FRAG_RESULT_DATAn locations | blend attachment count << 8 | colour write enables << 16 | (the pass's colour
attachments | blend from the pipeline << 7) << 24, d the location map (4 bits per attachment, 0xf unused), tid the bound blend draw
state's MRT note (MRT_CNTL count | uncapped count << 4 | FS cap << 8, 0xf unknown | alpha to coverage << 12; ~0 not noted).

Groups the passes by the fragment shader of their heaviest draw (type 13's hash) and prints, for the most expensive group (or the
one given), the median time of each draw index with its viewport, scissor, shader and blend, and how much of the pass's GPU time
the timed draws account for.
"""
import collections
import statistics
import struct
import sys

R = struct.Struct('<IIQQQQIIIIIIII')


def s16(v):
    return v - 0x10000 if v & 0x8000 else v


def main():
    data = open(sys.argv[1], 'rb').read()
    want = int(sys.argv[2], 16) if len(sys.argv) > 2 else None
    passes, detail, draws, colour = {}, {}, collections.defaultdict(dict), {}
    for off in range(0, len(data) - R.size + 1, R.size):
        typ, idx, t0, t1, t2, t3, a, b, c, d, tid, cpu0, cpu1, tid2 = R.unpack_from(data, off)
        if typ == 7:
            passes[t1] = dict(w=a & 0xffff, h=a >> 16, draws=c & 0xffff, us=(t3 - t2) if t2 and t3 else None)
        elif typ == 13:
            detail[t1] = cpu0
        elif typ == 23:
            draws[t1][a & 0xff] = dict(ns=t2, timed=(a >> 8) & 0xff, vp=(s16(b & 0xffff), s16(b >> 16), s16(c & 0xffff), s16(c >> 16)),
                                       sc=(s16(d & 0xffff), s16(d >> 16), tid & 0xffff, tid >> 16), fs=cpu0, verts=cpu1,
                                       instrs=tid2 & 0xffff, tex=(tid2 >> 16) & 0xff, blend=tid2 >> 24, outs=idx & 0xff)
        elif typ == 24:
            colour[(t1, a & 0xff)] = (c, d, tid)
    print(f'{len(passes)} passes, {len(draws)} with timed draws')
    groups = collections.defaultdict(list)
    for seq, ds in draws.items():
        p = passes.get(seq)
        if p and p['us']:
            groups[detail.get(seq)].append(seq)
    if not groups:
        return
    print(' pass GPU ms total  passes  med pass ms  med timed-draw sum ms  heaviest fs')
    order = sorted(groups, key=lambda h: -sum(passes[s]['us'] for s in groups[h]))
    for h in order[:8]:
        seqs = groups[h]
        tot = sum(passes[s]['us'] for s in seqs) / 1000
        med = statistics.median(passes[s]['us'] for s in seqs) / 1000
        sums = statistics.median(sum(x['ns'] for x in draws[s].values()) for s in seqs) / 1e6
        print(f'{tot:13.1f}  {len(seqs):6}  {med:11.2f}  {sums:21.2f}  {h:08x}' if h is not None else f'{tot:13.1f}  {len(seqs):6}')
    h = want if want is not None else order[0]
    seqs = groups[h]
    common = collections.Counter(len(draws[s]) for s in seqs).most_common(1)[0][0]
    seqs = [s for s in seqs if len(draws[s]) == common]
    print(f'\nfs {h:08x}: {len(seqs)} passes with {common} timed draws; median pass {statistics.median(passes[s]["us"] for s in seqs) / 1000:.2f} ms')
    print(' draw  med ms  viewport (x y w h)        scissor (x y w h)         verts  fs hash   instrs/tex outs  blend')
    for i in range(common):
        xs = [draws[s][i] for s in seqs if i in draws[s]]
        ms = statistics.median(x['ns'] for x in xs) / 1e6
        x = collections.Counter((x['vp'], x['sc'], x['verts'], x['fs'], x['instrs'], x['tex'], x['outs'], x['blend']) for x in xs).most_common(1)[0][0]
        vp, sc, verts, fs, instrs, tex, outs, blend = x
        print(f'{i:5}  {ms:6.2f}  {str(vp):25} {str(sc):25} {verts:6}  {fs:08x}  {instrs:5}/{tex:<3} {outs:4}  {"on" if blend & 1 else "off"} {blend >> 4:x}')
    if any((s, 0) in colour for s in seqs):
        print('\n draw  writes  atts  enables  pass colours  blend from  location map  MRT_CNTL  uncapped  FS cap  a2c')
        for i in range(common):
            xs = [colour[(s, i)] for s in seqs if (s, i) in colour]
            if not xs:
                continue
            (c, d, note), n = collections.Counter(xs).most_common(1)[0]
            locs = ' '.join('-' if (d >> 4 * k) & 0xf == 0xf else str((d >> 4 * k) & 0xf) for k in range(8))
            mask = c & 0xff
            wr = ','.join(str(k) for k in range(8) if mask >> k & 1) or 'none'
            if note == 0xffffffff:
                mrt = 'not noted'
            else:
                cap = (note >> 8) & 0xf
                mrt = f'{note & 0xf:8}  {(note >> 4) & 0xf:8}  {"?" if cap == 0xf else cap:>6}  {(note >> 12) & 1:3}'
            print(f'{i:5}  {wr:6}  {(c >> 8) & 0xff:4}  {(c >> 16) & 0xff:7x}  {(c >> 24) & 0x7f:12}  {"pipeline" if c >> 31 else "dynamic":10}  {locs:12}  {mrt}'
                  + (f'  ({n}/{len(xs)})' if n != len(xs) else ''))


if __name__ == '__main__':
    main()
