"""names.py OUT.json: each thread's frames as image + address (shared cache images unslid, the main program at 0x100000000)."""
import bisect, json, sys
j = json.load(open(sys.argv[1])); base = j['sc']['shared_cache_base_address']; slide = base - 0x180000000
images = sorted(j['images']); starts = [a for a, _ in images]
for t in j['threads']:
    print('---', t['tid'], t['name'] or '')
    for p in t['frames'][:40]:
        i = bisect.bisect_right(starts, p) - 1
        name, at = (images[i][1].rsplit('/', 1)[-1], p - images[i][0]) if i >= 0 else ('?', p)
        print('   %-28s %#x' % (name[:28], p - slide if p >= base else 0x100000000 + at))
