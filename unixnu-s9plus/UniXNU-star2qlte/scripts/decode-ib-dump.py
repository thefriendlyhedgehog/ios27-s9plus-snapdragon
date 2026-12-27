#!/usr/bin/env python3
"""Decodes the IB dump Sdm845GpuProbe's dumpIbs logs after a CP error ("s9gpu: ibdump" and "s9gpu: ibw" lines in an XNU
console log) into PM4 packets, named from Mesa's adreno_pm4.xml (and a6xx.xml for register writes). A type-7 opcode that has
no A6XX variant is marked "NOT A6XX": the A630's SQE rejects those with CP_OPCODE_ERROR.

    decode-ib-dump.py out/logs/m4-gpu62.xnu.txt [--xml DIR] [--gen 6]
"""
import argparse, re, sys
import xml.etree.ElementTree as ET
from pathlib import Path

DEFAULT_XML = Path(__file__).resolve().parents[3] / 'UniXNU/.cache/mesa-work/src/freedreno/registers/adreno'


def variant_ok(variants, gen):
    if not variants:
        return True
    for part in variants.split(','):
        part = part.strip()
        m = re.fullmatch(r'A(\d)XX(-)?(?:A(\d)XX)?', part)
        if not m:
            continue
        lo = int(m.group(1))
        hi = int(m.group(3)) if m.group(3) else (99 if m.group(2) else lo)
        if lo <= gen <= hi:
            return True
    return False


def strip_ns(root):
    for e in root.iter():
        if '}' in e.tag:
            e.tag = e.tag.split('}', 1)[1]
    return root


def load_opcodes(xml_dir, gen):
    root = strip_ns(ET.parse(xml_dir / 'adreno_pm4.xml').getroot())
    ops = {}   # value -> (name for gen or None, [all names])
    for enum in root.iter('enum'):
        if enum.get('name') != 'adreno_pm4_type3_packets':
            continue
        for v in enum.iter('value'):
            val = int(v.get('value'), 0)
            good, names = ops.get(val, (None, []))
            names = names + [v.get('name') + ('[' + v.get('variants') + ']' if v.get('variants') else '')]
            if good is None and variant_ok(v.get('variants'), gen):
                good = v.get('name')
            ops[val] = (good, names)
    return ops


def load_regs(xml_dir, gen):
    regs = {}
    for name in ('a6xx.xml', 'adreno_control_regs.xml', 'adreno_pipe_regs.xml'):
        path = xml_dir / name
        if not path.exists():
            continue
        root = strip_ns(ET.parse(path).getroot())
        for dom in root.iter('domain'):
            if dom.get('name') not in ('A6XX', 'A7XX'):
                continue
            for r in list(dom.iter('reg32')) + list(dom.iter('reg64')):
                if not variant_ok(r.get('variants'), gen):
                    continue
                off = int(r.get('offset'), 0)
                regs.setdefault(off, r.get('name'))
            for a in dom.iter('array'):
                if a.get('offset') is None or not variant_ok(a.get('variants'), gen):
                    continue
                base, stride, length = int(a.get('offset'), 0), int(a.get('stride', '1'), 0), int(a.get('length', '1'), 0)
                for i in range(length):
                    for r in list(a.iter('reg32')) + list(a.iter('reg64')):
                        regs.setdefault(base + i * stride + int(r.get('offset'), 0), f"{a.get('name')}[{i}].{r.get('name')}")
    return regs


def parse_log(path):
    bufs = {}   # index -> dict(iova, dwords, words{index: word})
    order = []
    for line in Path(path).read_text(errors='replace').splitlines():
        m = re.search(r's9gpu: ibdump (\d+) (0x[0-9a-f]+|0) (\d+)( named)? \(read (\d+), status (0x[0-9a-f]+|0)\)', line)
        if m:
            b = int(m.group(1))
            bufs[b] = {'iova': int(m.group(2), 16), 'dwords': int(m.group(3)), 'named': bool(m.group(4)),
                       'read': int(m.group(5)), 'status': m.group(6), 'words': {}}
            order.append(b)
            continue
        m = re.search(r's9gpu: ibw (\d+) (\d+)((?: [0-9a-f]{8})+)', line)
        if m and int(m.group(1)) in bufs:
            at = int(m.group(2))
            for i, w in enumerate(m.group(3).split()):
                bufs[int(m.group(1))]['words'][at + i] = int(w, 16)
        elif re.search(r's9gpu: (metal \d+ s: (ibdump|CP IB1|CP error))', line):
            print(line.strip())
    return bufs, order


def decode(buf, ops, regs, gen):
    words = buf['words']
    n = max(words) + 1 if words else 0
    i, bad = 0, []
    while i < n:
        h = words.get(i)
        if h is None:
            print(f'  {i:5d}: (missing)'); i += 1; continue
        t = h >> 28
        if t == 7:
            op, cnt = (h >> 16) & 0x7f, h & 0x3fff
            good, names = ops.get(op, (None, []))
            payload = [words.get(i + 1 + k) for k in range(min(cnt, 6))]
            ps = ' '.join('????????' if p is None else f'{p:08x}' for p in payload) + (' ...' if cnt > 6 else '')
            label = good or ('NOT A%dXX: ' % gen + (', '.join(names) if names else 'unknown'))
            if not good:
                bad.append((i, op, label))
            print(f'  {i:5d}: {h:08x} t7 {op:#04x} {label} ({cnt}) {ps}')
            i += 1 + cnt
        elif t == 4:
            reg, cnt = (h >> 8) & 0x7ffff, h & 0x7f
            vals = [words.get(i + 1 + k) for k in range(cnt)]
            for k, v in enumerate(vals[:8]):
                print(f'  {i:5d}: {"%08x" % h if k == 0 else " " * 8} t4 {reg + k:#06x} {regs.get(reg + k, "?")} = '
                      f'{"????????" if v is None else "%08x" % v}')
            if cnt > 8:
                print(f'  {"":5}  {"":8} t4 ... {cnt - 8} more')
            i += 1 + cnt
        else:
            print(f'  {i:5d}: {h:08x} NOT A PACKET HEADER (type {t}); the walk stops')
            bad.append((i, None, 'bad header'))
            break
    if n < buf['dwords']:
        print(f'  ({buf["dwords"] - n} dwords not dumped)')
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--xml', type=Path, default=DEFAULT_XML)
    ap.add_argument('--gen', type=int, default=6)
    a = ap.parse_args()
    ops, regs = load_opcodes(a.xml, a.gen), load_regs(a.xml, a.gen)
    bufs, order = parse_log(a.log)
    if not bufs:
        sys.exit('no "s9gpu: ibdump" lines in ' + a.log)
    every = []
    for b in order:
        buf = bufs[b]
        print(f'buffer {b}{" (named by an earlier one)" if buf["named"] else ""}: {buf["iova"]:#x}, {buf["dwords"]} dwords, '
              f'{len(buf["words"])} dumped, status {buf["status"]}')
        every += [(b,) + x for x in decode(buf, ops, regs, a.gen)]
    print('\nsuspects:' if every else '\nno opcode outside A%dXX and no bad header' % a.gen)
    for b, i, op, label in every:
        print(f'  buffer {b} dword {i}: {label}')


if __name__ == '__main__':
    main()
