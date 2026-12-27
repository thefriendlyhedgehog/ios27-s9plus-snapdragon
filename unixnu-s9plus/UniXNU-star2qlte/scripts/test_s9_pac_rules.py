"""Check s9_pac_rules against capstone: every rewrite decodes to the expected instruction on the same registers."""
import random, struct, sys
import capstone, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s9_pac_rules as R

md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
def dis(w):
    i = list(md.disasm(struct.pack('<I', w), 0))
    return (i[0].mnemonic, i[0].op_str) if i else None

EXPECT = {'retaa': 'ret', 'retab': 'ret', 'braa': 'br', 'brab': 'br', 'braaz': 'br', 'brabz': 'br',
          'blraa': 'blr', 'blrab': 'blr', 'blraaz': 'blr', 'blrabz': 'blr', 'eretaa': 'eret', 'eretab': 'eret',
          'pacga': 'mov', 'ldraa': 'ldr', 'ldrab': 'ldr'}
random.seed(1)
bad = Counter = {}
seen = {}
for name, mask, value in R.MATCH:
    for _ in range(4000):
        w = value | (random.getrandbits(32) & ~mask & 0xFFFFFFFF)
        before = dis(w)
        if before is None:
            continue   # not a valid encoding (capstone says undefined or unpredictable): real code has none
        new = R.rewrite(w)
        m, ops = before
        if new is None:
            seen.setdefault(f'{m} (left)', 0); seen[f'{m} (left)'] += 1
            assert m in ('ldraa', 'ldrab'), (name, m, ops)
            continue
        after = dis(new)
        assert after, (name, m, ops, hex(new))
        key = f'{m} -> {after[0]}'
        seen[key] = seen.get(key, 0) + 1
        if m in EXPECT:
            assert after[0] in (EXPECT[m], 'ldur'), (m, ops, after)
            if m.startswith(('br', 'blr')):
                assert after[1] == ops.split(',')[0], (m, ops, after)
            if m.startswith('ldra'):
                # same base, dest, offset and writeback
                b = ops.replace('#', ''); a = after[1].replace('#', '')
                assert b.replace(' ', '') == a.replace(' ', ''), (ops, after)
            if m == 'pacga':
                assert after[1] == ops.split(',')[0] + ', #0', (ops, after)
        elif m.startswith(('pac', 'aut', 'xpac')) or name.startswith('msr dit'):
            assert after[0] == 'nop', (m, after)
        elif name == 'mrs dit':
            assert after[0] == 'mov' and after[1].endswith('#0') and after[1].split(',')[0] == ops.split(',')[0], (ops, after)
        else:
            raise AssertionError((name, m, ops, after))
for k, v in sorted(seen.items()):
    print(f'{v:6} {k}')
print('ok')
