#!/usr/bin/env python3
"""The black box Sdm845Thermal.cpp writes into pmsg every 100 ms (s9box, on unless s9box=0), from a run's .pmsg.

Two boxes at log offsets 0xF000 and 0xF800 (RtLogDxe's layout, as xnu-log.py reads it: each 1 KiB block twice, the second
copy kept by the reset). Each: "S9BOX002" (or 001), records written, calendar seconds at the start, then 63 records of 8 words:
seq, ms, steps | hottest CPU sensor, console bytes, UFS commands, UFS state, polled cross-core signals, check word. DRAM
decays across the reset, so a record counts only if its check word fits; the two boxes fill each other's gaps.

S9BOX003 (2026-12-03): word 3 is the console's byte count in 16 bits, then how long ago the watchdog was fed and the
feeder's phase (4 bits) and the thermal thread's rescue feeds (4 bits, capped at 15). (wdog1/wdog2's kernels had the file
checks' age where phase and rescues are now.)

Usage: box-decode.py out/logs/<run>.pmsg [-n records]
One line per 100 ms tick, oldest first, with what moved since the tick before:
  ms, little/big MHz (* = changed), hottest CPU C, console +bytes, UFS +commands, UFS state, polled signals +n
UFS state: q<slots busy> (queued reads in flight), w<n> (threads waiting for LUN 0's lock), held <ms> (LUN 0's read in
progress), BROKEN (the driver gave up).
"""
import struct
import sys
import time

LITTLE = [300, 403, 480, 576, 652, 748, 825, 902, 979, 1056, 1132, 1228, 1324, 1420, 1516, 1612, 1689, 1766]
BIG = [825, 902, 979, 1056, 1209, 1286, 1363, 1459, 1536, 1612, 1689, 1766, 1843, 1920, 1996, 2092, 2169, 2246, 2323, 2400,
       2476, 2553, 2649, 2707, 2764, 2784, 2803]
BOXES, RECORDS, CHECK = (0xF000, 0xF800), 63, 0x53394258
PHASES = {1: 'top', 2: 'fed', 3: 'ufslog', 4: 'iolog', 5: 'sleep', 6: 'end seen', 7: 'reboot seen', 8: 'stopped (test)', 9: 'stopped (end)', 10: 'stopped (reboot)'}   # Sdm845UfsProbe.cpp gWdogPhase
MAGICS = {b'S9BOX001': 'xor', b'S9BOX002': 'hash', b'S9BOX003': 'hash3'}   # 001: box1's kernel (b52a91b5); 003: watchdog ages


def check(words, kind='hash'):
    """Sdm845Thermal.cpp's check word: a multiply hash (S9BOX002), or box1's XOR (S9BOX001), which let two flips of the
    same bit through."""
    h = CHECK
    if kind == 'xor':
        for x in words:
            h ^= x
        return h
    for x in words:
        h = ((h ^ x) * 0x9E3779B1) & 0xffffffff
        h ^= h >> 15
    return h


def mhz(table, step):
    return str(table[step]) if step < len(table) else f'step{step}'


def main():
    args = sys.argv[1:]
    show = 63
    if '-n' in args:
        i = args.index('-n')
        show = int(args[i + 1])
        del args[i:i + 2]
    d = open(args[0], 'rb').read()
    log = bytearray()
    for off in range(1012 + 1024, len(d), 2048):
        log += d[off:off + 1024]
    records, heads, kinds = {}, [], {}
    for base in BOXES:
        head = bytes(log[base:base + 16])
        if len(head) < 16:
            continue
        flips, kind = min((sum(bin(a ^ b).count('1') for a, b in zip(head[:8], m)), k) for m, k in MAGICS.items())
        written, secs = struct.unpack('<II', head[8:16])
        heads.append((base, flips, written, secs))
        if flips > 6:
            continue
        for r in range(RECORDS):
            w = struct.unpack('<8I', bytes(log[base + 16 + 32 * r:base + 48 + 32 * r]))
            if check(w[:7], kind) == w[7] and w[0] % RECORDS == r:
                records[w[0]] = w
                kinds[w[0]] = kind
    for base, flips, written, secs in heads:
        when = time.strftime('%Y-%m-%d %H:%M:%S', time.localtime(secs)) if 1_700_000_000 < secs < 2_100_000_000 else f'{secs}?'
        print(f'box {base:#x}: magic {flips} bits off, {written} records written, started {when}')
    # The write marker (2026-12-03 kernels): 16 bytes after each box's records, set just before (phase 1) and after (phase 2)
    # every OSM step write
    for base in BOXES:
        m = struct.unpack('<4I', bytes(log[base + 16 + 32 * RECORDS:base + 32 + 32 * RECORDS]))
        if m[0] == 0x50493953 and check(m[:3]) == m[3]:   # "S9IP" (box 0xf800's tail since 2026-12-03)
            print(f'cross-core poll at the last tick: idle pops capped {m[1]}, SGIs taken by all cores {m[2]}')
        elif m[0] == 0x52573953 and check(m[:3]) == m[3]:
            ph, dom, n, frm, to = m[2] >> 28, (m[2] >> 24) & 0xf, (m[2] >> 16) & 0xff, (m[2] >> 8) & 0xff, m[2] & 0xff
            t = LITTLE if dom == 0 else BIG
            print(f'last OSM write (box {base:#x}): {m[1] / 1e6:.6f} s, d{dom} {mhz(t, frm)} -> {mhz(t, to)} MHz, write #{n} (low 8 bits), '
                  + ('before it: the write never finished' if ph == 1 else 'after it' if ph == 2 else f'phase {ph}?'))
        elif any(m):
            print(f'write marker (box {base:#x}): damaged {m[0]:#x}')
    if not records:
        sys.exit('no intact records (no box in this pmsg, or the run never reached the thermal thread)')
    if any(kinds.get(k) == 'hash3' for k in kinds):
        kinds = {k: 'hash3' for k in kinds}
    seqs = sorted(records)
    print(f'{len(seqs)} intact records, seq {seqs[0]}..{seqs[-1]}; showing the last {min(show, len(seqs))}')
    prev = None
    for s in seqs[-show:]:
        _, ms, steps, con, cmds, ufs, ipi, _ = records[s]
        little, big, hot = steps & 0xff, (steps >> 8) & 0xff, struct.unpack('<h', struct.pack('<H', steps >> 16))[0]
        gap = '' if prev is None or s == prev[0] + 1 else f' (gap: {s - prev[0] - 1} lost)'
        ch_l = '*' if prev is not None and little != (prev[2] & 0xff) else ' '
        ch_b = '*' if prev is not None and big != ((prev[2] >> 8) & 0xff) else ' '
        ages = ''
        if kinds.get(s) == 'hash3':   # S9BOX003: console bytes in 16 bits, the watchdog's ages above them
            ages = f'  fed {((con >> 16) & 0xff) * 0.2:4.1f} s ago, feeder phase {PHASES.get((con >> 24) & 0xf, (con >> 24) & 0xf)}, rescued {con >> 28}'
            con &= 0xffff
            dcon = f'+{(con - prev[3]) & 0xffff}' if prev is not None else str(con)
        else:
            dcon = f'+{con - prev[3]}' if prev is not None else str(con)
        dcmd = f'+{cmds - prev[4]}' if prev is not None else str(cmds)
        dipi = 'n/a' if ipi == 0xffffffff else (f'+{ipi - prev[6]}' if prev is not None else str(ipi))
        state = []
        if ufs & 1:
            state.append('BROKEN')
        q = bin(ufs & 0xfe).count('1')
        if q:
            state.append(f'q{q}')
        if (ufs >> 8) & 0xff:
            state.append(f'w{(ufs >> 8) & 0xff}')
        if ufs >> 16:
            state.append(f'held {ufs >> 16} ms')
        print(f'{ms / 1000:8.1f} s  {mhz(LITTLE, little):>5}{ch_l}/{mhz(BIG, big):>5}{ch_b} MHz  {hot / 10:5.1f} C  '
              f'console {dcon:>6}  ufs {dcmd:>5} {" ".join(state) or "idle":<22} ipi {dipi}{ages}{gap}')
        prev = (s, ms, steps, con, cmds, ufs, ipi)


if __name__ == '__main__':
    main()
