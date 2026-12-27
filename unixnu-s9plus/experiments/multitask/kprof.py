#!/usr/bin/env python3
"""kprof.py KLOG BUILD [FIRST]: where the kernel spends a profiled process's time (s9prof=NAME s9profk=1), over the 23 windows from FIRST (default: the
first after window 40 with over 1100 samples): the function each sample was in, and the call chains by what the process asked for. BUILD is
UniXNU/out/star2qlte/ios-27.2.1-24B156/star2qlte-ios27, from the same build as the run. The kernel's names come from the unstripped mach.development; Apple's
extensions have none, so they show as extension+offset (64 KiB steps in the totals)."""
import bisect, collections, importlib.util, re, struct, subprocess, sys
K, BUILD = sys.argv[1], sys.argv[2]; first = int(sys.argv[3]) - 1 if len(sys.argv) > 3 else None
sys.argv = ['x']
s = importlib.util.spec_from_file_location('p', __file__.rsplit('/', 2)[0] + '/scroll/prof.py'); p = importlib.util.module_from_spec(s); s.loader.exec_module(p)
U = BUILD + '/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped'
syms = sorted((int(l[:16], 16), l[19:]) for l in subprocess.run(['nm', '-n', U], capture_output=True, text=True).stdout.split('\n') if re.match(r'[0-9a-f]{16} [tTsS] ', l))
d = open(BUILD + '/kernel/kernel.macho', 'rb').read()
def commands(at):
    off = at + 32
    for _ in range(struct.unpack_from('<I', d, at + 16)[0]):
        c, size = struct.unpack_from('<II', d, off); yield c, off, size; off += size
text = []   # (start, end, extension)
for c0, o, size in commands(0):
    if c0 != 0x80000035: continue
    _, fo, name = struct.unpack_from('<QQI', d, o + 8); name = d[o + name:o + size].split(b'\0')[0].decode()
    for c1, s1, _ in commands(fo):
        if c1 == 0x19 and d[s1 + 8:s1 + 24].rstrip(b'\0') == b'__TEXT_EXEC': text.append((*struct.unpack_from('<QQ', d, s1 + 24), name))
text = sorted((a, a + n, name) for a, n, name in text)
SLIDE = [a for a, _, n in text if n == 'com.apple.kernel'][0] - 0xfffffff007304000   # mach.development's own __TEXT_EXEC
starts = [a for a, _ in syms]
def kn(a):
    for lo, hi, name in text:
        if lo <= a < hi:
            if name != 'com.apple.kernel': return f"{name.split('.')[-1]}+{(a - lo) >> 12:x}xxx"
            n = syms[bisect.bisect_right(starts, a - SLIDE) - 1][1]
            if '_Z' in n: n = subprocess.run(['c++filt', n], capture_output=True, text=True).stdout.strip()
            return re.sub(r'\(.*', '', n).lstrip('_')
    return f'{a:#x}'
memo = {}
def k(a):
    if a not in memo: memo[a] = kn(a)
    return memo[a]
c = p.dsc.Cache(p.CACHE_DIR); um = {}
def u(a, sl):
    if a - sl not in um:
        try: um[a - sl] = re.sub(r' \+ .*', '', c.name(a - sl))
        except KeyError: um[a - sl] = '?'
    return um[a - sl]
ws = p.windows(K)
if first is None: first = [i for i, w in enumerate(ws) if i > 40 and w['samples'] > 1100][0]
leaf, incl, entry = collections.Counter(), collections.Counter(), collections.Counter(); tot = 0; chains = collections.Counter()
for w in ws[first:first + 23]:
    for n, tid, ker, pc, lr, fr in w['stacks']:
        if not ker: continue
        fr = [a for a in fr if a >> 32 == 0xfffffff0]
        if not fr: continue
        names = [k(a) for a in fr]; names = [names[0]] + [x for i, x in enumerate(names[1:]) if i or x != names[0]]
        tot += n; leaf[names[0]] += n; entry[u(pc, w['slide'])] += n
        for x in set(names): incl[x] += n
        chains[(u(pc, w['slide']).split(': ')[-1], ' < '.join(names[:9]))] += n
print('kernel samples', tot, 'from window', first + 1)
for title, table, count in (('in the function itself', leaf, 26), ('in it or below it', incl, 40), ('asked for by', entry, 12)):
    print('\n' + title)
    for name, n in table.most_common(count): print(f'{100 * n / tot:6.1f}% {name}')
print('\nchains')
for (e, ch), n in chains.most_common(22): print(f'{100 * n / tot:5.1f}% {e} <- {ch}')
