import json, sys, struct, capstone
r = json.load(open(sys.argv[1]))
classes = sys.argv[2].split('|')
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
for c in classes:
    imgs = sorted(((v.get(c, 0), k) for k, v in r['per_image'].items() if v.get(c)), reverse=True)
    print(f'## {c}: total {r["total"].get(c)} in {len(imgs)} images; top:', [(n, k.split("/")[-1]) for n, k in imgs[:8]])
    for img, a, w in r['samples'].get(c, [])[:6]:
        ins = list(md.disasm(struct.pack('<I', int(w, 16)), int(a, 16)))
        print('   ', img.split('/')[-1], a, ins[0].mnemonic + ' ' + ins[0].op_str if ins else '(undef)')
