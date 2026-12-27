#!/usr/bin/env python3
"""cpu.py KLOG...: over the app switching (22 s9cputop windows up to the last one with 'backboardd' busy), mean CPU of the named processes, and the
GPU submissions' kernel cost."""
import re, sys
for path in sys.argv[1:]:
    text = open(path, errors='replace').read()
    rows = [dict((n, float(p)) for n, p in re.findall(r'(\S+) \d+ ([\d.]+)%', l)) for l in re.findall(r's9cputop: 5 s: .*', text)]
    apps = [i for i, r in enumerate(rows) if any(k in r for k in ('Reminders', 'AppStore', 'Photos'))]
    rows = rows[apps[0] - 6:apps[-1] + 1] if apps else rows[-22:]
    names = ('SpringBoard', 'backboardd', 'kernel_task', 'runningboardd', 'launchd', 'logd', 'biomed', 'locationd', 'duetexpertd')
    print(path.split('/')[-1], len(rows), 'windows:', ' '.join(f"{n} {sum(r.get(n, 0) for r in rows) / len(rows):.1f}%" for n in names))
    sub = [(int(a), int(b), int(c)) for a, b, c in re.findall(r's9gpu: submits \d+ s: (\d+), (\d+) us each:.*?caches (\d+)', text)]
    busy = [s for s in sub if s[0] > 110]
    if busy:
        n = sum(s[0] for s in busy)
        print('   submissions', n, 'mean', sum(s[0] * s[1] for s in busy) // n, 'us, of it cache upkeep', sum(s[0] * s[2] for s in busy) // n, 'us')
