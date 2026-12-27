#!/usr/bin/env python3
"""Boot timelines (HANDOFF "Boot speed", docs/ios26-27.md "Boot speed on 24B156").

   python3 -I boot-timeline.py <name> [<name> ...]     a timed-run.sh run's logs in out/logs/: the whole boot, from the phone
                                                        leaving adb to the shell, one column per run
   python3 -I boot-timeline.py out/logs/<name>.xnu.txt  the old XNU-side view (s9ufsperf=2 or 3 perf lines)

The run mode needs STAMP=1 SHELL_SCRIPT=$PWD/boot-probe.sh USB=1 ./timed-run.sh <name> | tee out/logs/<name>.run.txt. It reads:
  <name>.run.txt      "left adb at ... (epoch N)", the Mac's clock;
  <name>.txt          RtLogDxe's log: ExitBootServices, in ms from the reset into UEFI;
  <name>.shell.txt    boot-probe.sh's output, each line stamped with the Mac's clock (STAMP=1): the phone's clock against the
                      Mac's, kernel_task's start (XNU's boot time: the phone's reset), and each process's start (whole seconds);
  <name>.mac-usb.txt  the first 2 s sample with the phone on the Mac's USB;
  <name>.pair.txt     usbmuxd listing the device, and the first validated pairing.
Times are seconds from the phone's reset into UEFI (as XNU's uptime counts) and, in brackets, from when it left adb."""
import os, re, sys
from datetime import datetime, timedelta

LOGS = os.environ.get('S9LOGS') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out', 'logs')


def xnu_view(path):
    text = re.sub(r'(s9[a-z0-9]+: )', r'\n\1', open(path, errors='replace').read())
    events = [('launchd exec', r'exec: pid 1 launchd,'), ('shared cache mapped', r'map_and_slide_2_np: \d+ files'),
              ('launchd hello', r'hello, launchd'), ('SpringBoard exec', r'exec: pid \d+ SpringBoard,'),
              ('s9devd (shell)', r'exec: pid \d+ s9devd,')]
    pending, seen, rows, last_cs = [], set(), [], None
    for line in text.split('\n'):
        for name, pat in events:
            if name not in seen and re.search(pat, line):
                seen.add(name); pending.append(name)
        m = re.search(r's9ufsperf: up (\d+) ms: (\d+) reads .*?(\d+) KiB/s\), .*?held (\d+) %, total (\d+) MiB', line)
        if m:
            up = int(m.group(1)) / 1000
            for name in pending: print(f'{up:7.1f} s  {name}')
            pending = []
            rows.append((up, int(m.group(3)), int(m.group(4)), int(m.group(5))))
        c = re.search(r's9ufsperf: up (\d+) ms: cs4k (\d+) MiB, read (\d+) ms, hash (\d+) ms, wall (\d+) ms \(workers (\d+)\)'
                      r'(?:; queued (\d+) \(Data (\d+)\), waits (\d+))?', line)
        if c: last_cs = c.groups()
    for name in pending: print(f'   ?      {name} (after the last perf line)')
    last = None
    for up, kibs, held, total in rows:
        if kibs > 5 * 1024: last = (up, total)
    if last: print(f'{last[0]:7.1f} s  boot reads done (the last 2 s above 5 MiB/s; {last[1]} MiB read by then)')
    if last_cs:
        mib, rd, hs, wall, workers, q, qd, waits = last_cs[1:]
        print(f'code-signature cache: {mib} MiB, wall {int(wall)/1000:.1f} s, read {int(rd)/1000:.1f} s and hash '
              f'{int(hs)/1000:.1f} s (summed over {workers} workers)' + (f'; queued reads {q} ({qd} on Data), slot waits {waits}' if q else ''))


def read(path):
    try:
        return open(path, errors='replace').read()
    except OSError:
        return ''


def mac_clock(hms, ref):
    """HH:MM:SS on the Mac's clock, on the day of epoch `ref` (or the next day, past midnight)."""
    day = datetime.fromtimestamp(ref)
    t = datetime.strptime(hms, '%H:%M:%S').replace(year=day.year, month=day.month, day=day.day)
    if t.timestamp() < ref - 12 * 3600: t += timedelta(days=1)
    return t.timestamp()


def run_view(name):
    base = os.path.join(LOGS, name)
    ev = {}
    m = re.search(r'left adb at \S+ \(epoch (\d+)\)', read(base + '.run.txt'))
    adb = int(m.group(1)) if m else None
    m = re.findall(r'^\s*(\d+) ExitBootServices (?:-> Success|called)', read(base + '.txt'), re.M)
    ebs = int(m[-1]) / 1000 if m else None
    shell = read(base + '.shell.txt').splitlines()
    # the phone's clock on the Mac's: phone epoch minus the Mac's stamp of the same line (the ssh hop is a few ms)
    off = local = None
    procs = {}
    for line in shell:
        m = re.match(r'([\d.]+) == phone epoch ([\d.]+) local (\S+ \S+)', line)
        if m and off is None:
            off = float(m.group(2)) - float(m.group(1))
            local = float(m.group(2)) - datetime.strptime(m.group(3), '%Y-%m-%d %H:%M:%S').timestamp()
            ev['shell answers'] = float(m.group(1))
        m = re.match(r'[\d.]+\s+(\d+) (\w{3} \w{3} +\d+ \d\d:\d\d:\d\d \d{4}) +\S+ +\S+ +(.*)$', line)
        if m and local is not None:
            t = datetime.strptime(re.sub(' +', ' ', m.group(2)), '%a %b %d %H:%M:%S %Y').timestamp() + local - off
            procs.setdefault(int(m.group(1)), (t, os.path.basename(m.group(3).strip())))
    if 0 in procs: ev['reset'] = procs[0][0]
    if 1 in procs: ev['launchd exec'] = procs[1][0]
    for label, comm in (('SpringBoard exec', 'SpringBoard'), ('backboardd exec', 'backboardd'), ('lockdownd exec', 'lockdownd'),
                        ('s9devd exec', 's9devd'), ('dropbear exec', 'dropbear')):
        ts = [t for t, c in procs.values() if c == comm]
        if ts: ev[label] = min(ts)
    starts = sorted(t for p, (t, c) in procs.items() if p > 1)
    if starts:
        ev['half the processes started'] = starts[len(starts) // 2]
        ev['90% of them started'] = starts[int(len(starts) * 0.9)]
    if 'reset' in ev and ebs is not None: ev['ExitBootServices'] = ev['reset'] + ebs
    ref = adb or (ev.get('reset') or 0)
    cur = None
    for line in read(base + '.mac-usb.txt').splitlines():
        m = re.match(r'== (\d\d:\d\d:\d\d)', line)
        if m: cur = m.group(1); continue
        if cur and 'vid 1452' in line and 'Hub@' not in line and "on the Mac's USB" not in ev:
            ev['on the Mac\'s USB'] = mac_clock(cur, ref)
    pair = read(base + '.pair.txt')
    m = re.search(r'^(\d\d:\d\d:\d\d) usbmuxd lists the device', pair, re.M)
    if m: ev['usbmuxd lists it'] = mac_clock(m.group(1), ref)
    m = re.search(r'^(\d\d:\d\d:\d\d) validate: SUCCESS', pair, re.M)
    if m: ev['paired (validated)'] = mac_clock(m.group(1), ref)
    if adb: ev['left adb'] = adb
    return ev, len(procs)


ORDER = ['left adb', 'reset', 'ExitBootServices', 'launchd exec', 'backboardd exec', 'lockdownd exec', 'SpringBoard exec',
         's9devd exec', 'dropbear exec', 'half the processes started', '90% of them started', 'on the Mac\'s USB',
         'usbmuxd lists it', 'shell answers', 'paired (validated)']


def main(argv):
    if len(argv) == 1 and argv[0].endswith('.txt'):
        return xnu_view(argv[0])
    runs = [(n, *run_view(n)) for n in argv]
    print('| event | ' + ' | '.join(f'`{n}`' for n, _, _ in runs) + ' |')
    print('|---|' + '---|' * len(runs))
    for e in ORDER:
        cells = []
        for _, ev, _ in runs:
            if e not in ev: cells.append('?'); continue
            r, a = ev.get('reset'), ev.get('left adb')
            up = f'{ev[e] - r:.1f}' if r is not None else '?'
            cells.append(up + (f' ({ev[e] - a:.0f})' if a is not None and e != 'left adb' else ''))
        print(f'| {e} | ' + ' | '.join(cells) + ' |')
    print('| processes listed | ' + ' | '.join(str(n) for _, _, n in runs) + ' |')
    print('\nSeconds from the reset into UEFI (XNU\'s uptime origin), and in brackets from when the phone left adb. Process starts'
          ' have whole-second resolution; the Mac\'s USB sample, 2 s.')


if __name__ == '__main__':
    main(sys.argv[1:])
