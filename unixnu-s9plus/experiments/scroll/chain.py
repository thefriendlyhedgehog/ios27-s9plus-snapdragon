#!/usr/bin/env python3
"""How the render server's frames follow each other, from a frames.trace (run.sh TRACE=1, entry xnu-ios27-passes).

  python3 -I chain.py out/logs/NAME.frames.trace [FROM_S TO_S] [--list N]

Command buffers (type 1: t0 created, t1 committed, t2 submitted, t3 completed, a passes, c kpx) and waits (type 2 waitUntilCompleted, 3
waitUntilScheduled). For consecutive render command buffers under 200 ms apart it prints the median of each leg: created to committed (CoreAnimation's
own encoding), committed to submitted (the encode and scheduler threads), submitted to completed (GPU and its queue), and how the next one's
creation lies to this one's milestones. Times in ms; seconds count from the first record.
"""
import struct, statistics, sys
REC = struct.Struct('<IIQQQQIIIIIIII')
args = [a for a in sys.argv[1:] if not a.startswith('--')]
listed = int(sys.argv[sys.argv.index('--list') + 1]) if '--list' in sys.argv else 0
if listed:
    args.remove(str(listed))
data = open(args[0], 'rb').read()
cbs, waits, names = [], [], {}
for off in range(0, len(data) - REC.size + 1, REC.size):
    t, i, t0, t1, t2, t3, a, b, c, d, tid, c0, c1, tid2 = REC.unpack_from(data, off)
    if t == 1:
        cbs.append((t0, t1, t2, t3, a, b, c, d, tid, tid2))
    elif t in (2, 3):
        waits.append((t0, t1, t, tid, a))
    elif t == 4:
        names[tid] = struct.pack('<QQQ', t0, t1, t2).split(b'\0')[0].decode(errors='replace')
cbs.sort()
base = cbs[0][0]
lo, hi = (float(args[1]), float(args[2])) if len(args) > 2 else (0, 1e9)
win = [x for x in cbs if lo <= (x[0] - base) / 1e6 < hi]
per = {}
for x in cbs:
    if x[4]:
        per[(x[0] - base) // 10000000 * 10] = per.get((x[0] - base) // 10000000 * 10, 0) + 1
print('render command buffers per 10 s:', ' '.join(f'{k}:{v}' for k, v in sorted(per.items())))
print('threads:', names)
f = [x for x in win if x[4]]
legs = {k: [] for k in ('interval', 'create>commit', 'commit>submit', 'submit>complete', 'next create - commit', 'next create - submit', 'next create - complete')}
for x, y in zip(f, f[1:]):
    if y[0] - x[0] > 200000 or not x[2]:
        continue
    for k, v in zip(legs, (y[0] - x[0], x[1] - x[0], x[2] - x[1], x[3] - x[2], y[0] - x[1], y[0] - x[2], y[0] - x[3])):
        legs[k].append(v / 1000)
for k, v in legs.items():
    if v:
        v.sort()
        print(f'{k:24} n {len(v):4}  p10 {v[len(v)//10]:7.1f}  median {statistics.median(v):7.1f}  p90 {v[len(v)*9//10]:7.1f}')
w = [x for x in waits if lo <= (x[0] - base) / 1e6 < hi]
print(f'{len(w)} waits, {sum(x[1]-x[0] for x in w)/1000:.0f} ms')
for x in win[:listed]:
    print(f'{(x[0]-base)/1000:10.1f} create  +{(x[1]-x[0])/1000:5.1f} commit  +{(x[2]-x[1])/1000 if x[2] else -1:5.1f} submit  +{(x[3]-(x[2] or x[1]))/1000:5.1f} complete  '
          f'passes {x[4]} draws {x[5]} kpx {x[6]} blits {x[7]} by {names.get(x[8], x[8])}')
