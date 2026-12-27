import sys, random, struct
sys.path.insert(0, sys.argv[1])
import census, capstone
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
md.mode = capstone.CS_MODE_ARM
from collections import Counter
for name, g, mask, val in census.CLASSES:
    c = Counter()
    for _ in range(3000):
        w = val | (random.getrandbits(32) & ~mask & 0xFFFFFFFF)
        ins = list(md.disasm(struct.pack('<I', w), 0))
        c[ins[0].mnemonic if ins else '(undef)'] += 1
    print(f'{name:35} {dict(c.most_common(8))}')
