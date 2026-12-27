#!/usr/bin/env python3
"""The "s9therm:" lines of a run's log (package/Sdm845Thermal.cpp) as a table, one row per 10 s report:

    python3 -I therm-log.py out/logs/<name>.xnu.txt [--tsv out.tsv]

Columns: seconds since the thermal thread started, the hottest CPU sensor over the 10 s, the CPU sensors at the report, GPU
and memory, then for each cluster (d0 little, d1 big) the average MHz over the 10 s, the busiest CPU's share, the cap and the
LMh vote. Cap changes are listed after the table, then a summary.
"""
import re
import sys

temps = re.compile(r's9therm: (\d+) s: cpu0-3 (\S+) (\S+) (\S+) (\S+) cl0 (\S+), cpu4-7 (\S+) (\S+) (\S+) (\S+) cl1 (\S+), '
                   r'max (\S+), gpu (\S+)/(\S+), mem (\S+), aoss (\S+) C')
dom = re.compile(r's9therm: (\d+) s: d(\d) step (\d+) (\d+) MHz \(cap (\d+), vote (\d+)\), avg (\d+) MHz, busiest (\d+)%, '
                 r'(\d+) changes, capped (\d+) s')
cap = re.compile(r's9therm: (\d+) s: cpu (\S+) C: cap little (\d+) MHz, big (\d+) MHz')


def num(text):
    try:
        return float(text)
    except ValueError:
        return None


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    rows, caps, head = {}, [], []
    with open(sys.argv[1], errors='replace') as f:
        for line in f:
            if 's9therm:' not in line:
                continue
            line = line[line.index('s9therm:'):].rstrip()
            if m := temps.match(line):
                s = int(m[1])
                rows.setdefault(s, {}).update(max=num(m[12]), cpu=[num(x) for x in m.groups()[1:11]], gpu=num(m[14]),
                                              mem=num(m[15]))
            elif m := dom.match(line):
                rows.setdefault(int(m[1]), {})[f'd{m[2]}'] = dict(step=int(m[3]), mhz=int(m[4]), cap=int(m[5]), vote=int(m[6]),
                                                                   avg=int(m[7]), busy=int(m[8]), changes=int(m[9]),
                                                                   capped=int(m[10]))
            elif m := cap.match(line):
                caps.append((int(m[1]), m[2], int(m[3]), int(m[4])))
            else:
                head.append(line)
    for line in head:
        print(line)
    out = ['s\tmax C\tcpu0-3 C\tcl0\tcpu4-7 C\tcl1\tgpu C\tmem C\td0 avg MHz\td0 busy%\td0 cap\td0 vote\t'
           'd1 avg MHz\td1 busy%\td1 cap\td1 vote']
    for s in sorted(rows):
        r = rows[s]
        if 'cpu' not in r:
            continue
        c = ['-' if v is None else f'{v:.1f}' for v in r['cpu']]
        d0, d1 = r.get('d0', {}), r.get('d1', {})
        out.append('\t'.join(str(x) for x in (s, r['max'], ' '.join(c[0:4]), c[4], ' '.join(c[6:10]), c[5], r['gpu'], r['mem'],
                                               d0.get('avg'), d0.get('busy'), d0.get('cap'), d0.get('vote'),
                                               d1.get('avg'), d1.get('busy'), d1.get('cap'), d1.get('vote'))))
    print('\n'.join(out))
    if '--tsv' in sys.argv:
        with open(sys.argv[sys.argv.index('--tsv') + 1], 'w') as f:
            f.write('\n'.join(out) + '\n')
    if caps:
        print(f'\n{len(caps)} cap changes:')
        for s, t, little, big in caps:
            print(f'  {s} s: {t} C -> little {little} MHz, big {big} MHz')
    full = [r for r in rows.values() if 'cpu' in r and r['max'] is not None]
    if full:
        hottest = max(full, key=lambda r: r['max'])
        last = rows[max(s for s in rows if 'cpu' in rows[s])]
        print(f'\nsummary: {len(full)} reports, hottest {hottest["max"]} C, last {last["max"]} C; '
              + ', '.join(f'd{d} capped {last.get(f"d{d}", {}).get("capped", "?")} s' for d in (0, 1)))


main()
