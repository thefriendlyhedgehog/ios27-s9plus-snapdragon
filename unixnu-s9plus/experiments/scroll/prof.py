#!/usr/bin/env python3
"""prof.py KLOG [FIRST-LAST] [--callers TEXT]: where a process's CPU time goes, from s9-prof.patch's lines (s9prof=<name>).

Lists the 5 s windows (samples, how many in the kernel, the busiest threads), then adds up the windows FIRST to LAST (1-based; default: every window
whose busiest thread used at least 50 % of a CPU) and names the most sampled PCs and LRs: in the shared cache with
dsc-symbolize.py, in the GPU plugin with its dSYM, in Turnip with the unstripped build (atos). A sample taken while the thread was
in the kernel is its kernel entry site, marked [in the kernel]. Each window prints only its 32 most sampled PCs, so the shares
are of those, not of every sample.

Since prof60 each window also prints its 24 most sampled user stacks (the PC, its LR and the frame-pointer chain's return
addresses); they are summed as symbolized call chains. --callers TEXT keeps the stacks whose PC's function contains TEXT (say
posix_madvise) and counts the first caller outside libsystem_* and libdyld, then lists those stacks' chains.
"""
import collections
import importlib.util
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
S9 = HERE.parents[2]
UNIXNU = S9 / 'UniXNU'
CACHE_DIR = S9 / 'unixnu-s9plus/out/mnt/systemos/System/Library/Caches/com.apple.dyld'   # the SystemOS image, mounted (INSTALL.md)
# (name, binary atos reads, __TEXT vmsize of the copy on #30)
IMAGES = [
    ('NativeAdrenoMetal', UNIXNU / 'build/adreno-metal-plugin27/NativeAdrenoMetal.dSYM', 0x1440000),
    ('libvulkan_freedreno', UNIXNU / 'build/mesa-tu-ios27/src/freedreno/vulkan/libvulkan_freedreno.dylib', 0xf00000),
]

spec = importlib.util.spec_from_file_location('dsc', S9 / 'unixnu-s9plus/UniXNU-star2qlte/scripts/dsc-symbolize.py')
dsc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dsc)


def windows(path):
    out, cur = [], None
    for line in open(path, errors='replace'):
        m = re.search(r's9prof: pid (\d+) 5 s: (\d+) samples, (\d+) in the kernel, (\d+) lost, slide (0x[0-9a-f]+|0)', line)
        if m:
            cur = {'pid': int(m[1]), 'samples': int(m[2]), 'kernel': int(m[3]), 'lost': int(m[4]), 'slide': int(m[5], 16),
                   'threads': [], 'pcs': [], 'stacks': [], 'bins': []}
            out.append(cur)
            continue
        if not cur:
            continue
        m = re.search(r"s9prof: thread (\d+) '([^']*)' ([\d.]+)% samples (\d+)", line)
        if m:
            cur['threads'].append((int(m[1]), m[2], float(m[3]), int(m[4])))
            continue
        m = re.search(r's9prof: bins (\d+)((?: [0-9a-f]+:\d+)+)', line)
        if m:
            cur['bins'] += [(int(m[1]), int(x.split(':')[0], 16) << 6, int(x.split(':')[1])) for x in m[2].split()]
            continue
        m = re.search(r's9prof: pc (0x[0-9a-f]+|0) lr (0x[0-9a-f]+|0) tid (\d+)( k)? n (\d+) region (0x[0-9a-f]+|0)\+(0x[0-9a-f]+|0) '
                      r'off (0x[0-9a-f]+|0)', line)
        s = re.search(r's9prof: stack n (\d+) tid (\d+)( k)? pc (0x[0-9a-f]+|0) lr (0x[0-9a-f]+|0) fr((?: 0x[0-9a-f]+)*)', line)
        if s:
            cur['stacks'].append((int(s[1]), int(s[2]), bool(s[3]), int(s[4], 0), int(s[5], 0),
                                  [int(x, 0) for x in s[6].split()]))
            continue
        if m:
            cur['pcs'].append((int(m[1], 0), int(m[2], 0), int(m[3]), int(m[5]), int(m[6], 0), int(m[7], 0), int(m[8], 0),
                               bool(m[4])))
    return out


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    args = sys.argv[1:]
    callers = None
    if '--callers' in args:
        i = args.index('--callers')
        callers = args[i + 1]
        del args[i:i + 2]
    bins = '--bins' in args
    if bins:
        args.remove('--bins')
    sys.argv = [sys.argv[0]] + args
    ws = windows(sys.argv[1])
    if not ws:
        sys.exit('no s9prof lines')
    names = {}
    for i, w in enumerate(ws, 1):
        top = ', '.join(f"{n or tid} {pct:.0f}%" for tid, n, pct, _ in w['threads'][:4])
        for tid, n, _, _ in w['threads']:
            names[tid] = n or str(tid)
        print(f"{i:3} pid {w['pid']} {w['samples']:5} samples ({w['kernel']} in the kernel), {w['lost']} lost: {top}")
    if len(sys.argv) > 2:
        a, b = (int(x) for x in sys.argv[2].split('-'))
        chosen = ws[a - 1:b]
    else:
        chosen = [w for w in ws if w['threads'] and w['threads'][0][2] >= 50]
    print(f'\n{len(chosen)} windows')
    cache = dsc.Cache(CACHE_DIR)
    # images outside the cache: base = region start - file offset; the region's size says which binary when the entry is whole
    bases = {}
    for w in ws:
        for pc, lr, tid, n, start, size, off, _ in w['pcs']:
            for name, _, text in IMAGES:
                if size == text and off == 0:
                    bases.setdefault(name, start)
    label = {}

    def name_of(address, slide):
        key = (address, slide)
        if key in label:
            return label[key]
        text = None
        try:
            got = cache.name(address - slide)
            if got != 'not in the cache':
                text = got
        except KeyError:
            pass
        if text is None:
            for name, binary, size in IMAGES:
                base = bases.get(name)
                if base is not None and base <= address < base + size:
                    sym = subprocess.run(['atos', '-o', str(binary), '-l', hex(base), hex(address)], capture_output=True,
                                         text=True).stdout.strip()
                    text = f'{name}: {re.sub(r" \(in [^)]*\)", "", sym)}'
                    break
        label[key] = text or f'? {address:#x}'
        return label[key]

    def func(text):
        return re.sub(r' \+ (0x[0-9a-f]+|\d+)$', '', re.sub(r' \([^()]*:\d+\)$', '', text))

    # --bins: the busiest thread's whole profile by function (since prof9: every sample, by 64 bytes of code)
    if bins:
        whole = collections.Counter()
        # one atos per image for every address, not one per address
        for name, binary, size in IMAGES:
            base = bases.get(name)
            if base is None:
                continue
            wanted = sorted({(pc + 32, w['slide']) for w in chosen for _, pc, _ in w['bins'] if base <= pc + 32 < base + size})
            for i in range(0, len(wanted), 1000):
                part = wanted[i:i + 1000]
                got = subprocess.run(['atos', '-o', str(binary), '-l', hex(base)] + [hex(x) for x, _ in part], capture_output=True,
                                     text=True).stdout.splitlines()
                for key, sym in zip(part, got):
                    label[key] = f'{name}: {re.sub(r" \(in [^)]*\)", "", sym.strip())}'
        for w in chosen:
            for tid, pc, n in w['bins']:
                whole[func(name_of(pc + 32, w['slide']))] += n
        every = sum(whole.values())
        images = collections.Counter()
        for f, n in whole.items():
            images[f.split(':')[0]] += n
        print(f'{every} samples of the busiest thread, by image:')
        for f, n in images.most_common(12):
            print(f'  {100 * n / every:5.1f}%  {f}')
        print('by function:')
        for f, n in whole.most_common(90):
            print(f'  {100 * n / every:5.1f}%  {f}')
        return

    total = 0
    by_pc, by_lr, by_thread, by_thread_func = (collections.Counter() for _ in range(4))
    for w in chosen:
        for pc, lr, tid, n, start, size, off, k in w['pcs']:
            total += n
            f = func(name_of(pc, w['slide'])) + (' [in the kernel]' if k else '')
            by_pc[f] += n
            by_lr[func(name_of(lr, w['slide']))] += n
            by_thread[names.get(tid, str(tid))] += n
            by_thread_func[(names.get(tid, str(tid)), f)] += n
    print(f'{total} samples in the printed PCs')
    for title, counter in (('threads', by_thread), ('functions (PC)', by_pc), ('callers (LR)', by_lr),
                           ('thread / function', by_thread_func)):
        print(f'\n{title}:')
        for key, n in counter.most_common(30):
            print(f'  {100 * n / total:5.1f}%  {n:6}  {key if isinstance(key, str) else " / ".join(key)}')

    chains = collections.Counter()
    for w in chosen:
        for n, tid, k, pc, lr, frames in w['stacks']:
            chain = [func(name_of(pc, w['slide'])) + (' [in the kernel]' if k else '')]
            for address in [lr] + frames:
                f = func(name_of(address, w['slide']))
                if f != chain[-1]:
                    chain.append(f)
            chains[(names.get(tid, str(tid)),) + tuple(chain)] += n
    if not chains:
        return
    stacked = sum(chains.values())
    print(f'\n{stacked} samples in the printed stacks; the most sampled call chains:')
    for key, n in chains.most_common(12):
        print(f'  {100 * n / stacked:5.1f}%  {n:6}  {key[0]}')
        for f in key[1:]:
            print(f'                   {f}')
    if callers:
        picked = {key: n for key, n in chains.items() if callers in key[1]}
        hit = sum(picked.values())
        print(f'\n{hit} stacked samples whose function contains {callers!r}; first caller outside libsystem_*/libdyld:')
        first = collections.Counter()
        for key, n in picked.items():
            outside = next((f for f in key[2:] if not re.match(r'(libsystem_|libdyld|\? )', f)), '(none)')
            first[(key[0], outside)] += n
        for key, n in first.most_common(25):
            print(f'  {100 * n / max(hit, 1):5.1f}%  {n:6}  {" / ".join(key)}')
        print('\ntheir chains:')
        for key, n in sorted(picked.items(), key=lambda kv: -kv[1])[:10]:
            print(f'  {100 * n / max(hit, 1):5.1f}%  {n:6}  {key[0]}')
            for f in key[1:]:
                print(f'                   {f}')


if __name__ == '__main__':
    main()
