"""The PAC and unsupported-instruction rewrite rules for arm64e code on the Cortex-A75 (no FEAT_PAuth).

unixnu-s9plus/docs/ios26-27.md, section 4. One table, used by:
  - s9-prelink-plain.py: the ahead-of-time pass over the fileset kexts' text;
  - s9-code-ranges.py: the host-side twin of the kernel's page-in rewriter (it checks the kernel rules give the same words).
The kernel's page-in rewriter (s9-pac-pagein.patch) implements the same rules in C; keep the two in step.

Every rule rewrites one 32-bit word into one 32-bit word, so no code moves:
  retaa/retab                       -> ret
  braa/brab/braaz/brabz Xn          -> br Xn
  blraa/blrab/blraaz/blrabz Xn      -> blr Xn
  eretaa/eretab                     -> eret
  pac*/aut*/xpac* (data-processing) -> nop
  pacga Xd, Xn, Xm                  -> movz Xd, #0     (a PACGA result has its low 32 bits zero; eor's weren't, m4-ios27-loc1)
  ldraa/ldrab Xt, [Xn, #imm]{!}     -> ldr (unsigned offset), ldur, or ldr (pre-index), when the offset fits; else left
  mrs Xt, dit                       -> movz Xt, #0     (FEAT_DIT absent: DIT reads as 0)
  msr dit, Xt / msr dit, #imm       -> nop
Hint-space PAC (paciasp, autibsp, pac*1716, xpaclri, ...) and BTI are NOPs already and are left alone.
FJCVTZS and FCMA are not rewritten (they don't fit one word): the kernel emulates them (s9-undef-emulate.patch).

The data rule (guard()) is shared by both passes, so they decide alike. Every candidate in an instruction section is
rewritten, except those inside the image's declared data-in-code regions (LC_DATA_IN_CODE). The 21H461 arm64 cache has no
word matching these rules in 471 M words, so data that looks like a PAC instruction is not a practical risk, while a
decodability guard misses real code: auth stubs at a section's end next to a string, SME code the disassembler doesn't
know, small leaf functions between literal pools. That guard stays as a report only ("suspects": candidates whose words on
both sides fail to decode and whose run has no PAC/BTI prologue), for review.
"""
import numpy as np

NOP, RET, ERET = 0xD503201F, 0xD65F03C0, 0xD69F03E0

# (name, mask, value) for every word the rules change; the kernel's switch tests the same masks in this order.
MATCH = [
    ('retaa/retab', 0xFFFFFBFF, 0xD65F0BFF),
    ('br*aaz/br*abz', 0xFFFFF81F, 0xD61F081F),
    ('blr*aaz/blr*abz', 0xFFFFF81F, 0xD63F081F),
    ('braa/brab', 0xFFFFF800, 0xD71F0800),
    ('blraa/blrab', 0xFFFFF800, 0xD73F0800),
    ('eretaa/eretab', 0xFFFFFBFF, 0xD69F0BFF),
    ('pacga', 0xFFE0FC00, 0x9AC03000),
    ('dp1-pac', 0xFFFF0000, 0xDAC10000),
    ('ldraa/ldrab', 0xFF200400, 0xF8200400),
    ('mrs dit', 0xFFFFFFE0, 0xD53B42A0),
    ('msr dit,reg', 0xFFFFFFE0, 0xD51B42A0),
    ('msr dit,#imm', 0xFFFFF0FF, 0xD503405F),
]


def rewrite(word):
    """The replacement of one instruction word, or None to leave it (not a rule, or an ldraa that doesn't fit)."""
    rn = (word >> 5) & 31
    if word & 0xFFFFFBFF == 0xD65F0BFF:
        return RET
    if word & 0xFFFFF81F == 0xD61F081F or word & 0xFFFFF800 == 0xD71F0800:
        return 0xD61F0000 | rn << 5
    if word & 0xFFFFF81F == 0xD63F081F or word & 0xFFFFF800 == 0xD73F0800:
        return 0xD63F0000 | rn << 5
    if word & 0xFFFFFBFF == 0xD69F0BFF:
        return ERET
    if word & 0xFFE0FC00 == 0x9AC03000:
        return 0xD2800000 | (word & 0x1F)                # movz Xd, #0: every signature is 0, low half zero as PACGA's
    if word & 0xFFFF0000 == 0xDAC10000:
        op = (word >> 10) & 0x3F
        if op <= 7 or (8 <= op <= 15 and rn == 31) or (op in (16, 17) and rn == 31):
            return NOP
        return None
    if word & 0xFF200400 == 0xF8200400:
        rt = word & 31
        imm10 = ((word >> 22) & 1) << 9 | (word >> 12) & 0x1FF
        offset = (imm10 - 0x400 if imm10 & 0x200 else imm10) * 8
        if (word >> 11) & 1:                                # pre-index, writeback
            if -256 <= offset <= 255:
                return 0xF8400C00 | (offset & 0x1FF) << 12 | rn << 5 | rt
            return None
        if 0 <= offset <= 32760:
            return 0xF9400000 | (offset // 8) << 10 | rn << 5 | rt
        if -256 <= offset < 0:
            return 0xF8400000 | (offset & 0x1FF) << 12 | rn << 5 | rt
        return None
    if word & 0xFFFFFFE0 == 0xD53B42A0:
        return 0xD2800000 | (word & 31)
    if word & 0xFFFFFFE0 == 0xD51B42A0 or word & 0xFFFFF0FF == 0xD503405F:
        return NOP
    return None


def candidates(words):
    """Indexes of words any rule may change (numpy, fast), in ascending order."""
    hit = np.zeros(len(words), dtype=bool)
    for _, mask, value in MATCH:
        hit |= (words & np.uint32(mask)) == np.uint32(value)
    return np.nonzero(hit)[0]


RADIUS = 6
# paciasp, pacibsp, bti c, bti j, bti jc
PROLOGUES = (0xD503233F, 0xD503237F, 0xD503245F, 0xD503249F, 0xD50324DF)
_CHUNK = 1 << 16
_md = None


def undecodable(buf):
    """A bool per 32-bit word of buf: True where capstone decodes no instruction. A64 words decode independently."""
    global _md
    if _md is None:
        import capstone
        _md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    n = len(buf) // 4
    bad = np.zeros(n, dtype=bool)
    for base in range(0, n, _CHUNK // 4):
        end = min(n, base + _CHUNK // 4)
        pos = base
        while pos < end:
            count = 0
            for _ in _md.disasm_lite(buf[pos * 4:end * 4], 0):
                count += 1
            pos += count
            if pos < end:
                bad[pos] = True
                pos += 1
    return bad


def guard(words, bad, data=None):
    """(rewrite, exclude, unfit, suspects) word indexes. data: a bool per word, True inside a data-in-code region (or None).
    rewrite: the candidates to change; exclude: those in data; unfit: those no rule fits; suspects: rewritten candidates the
    decodability heuristic would have taken for data (a report, not a decision)."""
    cand = candidates(words)
    if not len(cand):
        return cand, cand, cand, cand
    n = len(words)
    c = np.concatenate(([0], np.cumsum(bad, dtype=np.int64)))
    lo, hi = cand - RADIUS, cand + RADIUS + 1
    left = (lo >= 0) & ((c[cand + 1] - c[np.maximum(lo, 0)]) == 0)
    right = (hi <= n) & ((c[np.minimum(hi, n)] - c[cand]) == 0)
    idx = np.arange(n)
    run_start = np.maximum.accumulate(np.where(bad, idx, -1)) + 1
    pro = np.isin(words, np.array(PROLOGUES, dtype=words.dtype))
    last_pro = np.maximum.accumulate(np.where(pro, idx, -1))
    prologue = (~bad[cand]) & (last_pro[cand] >= run_start[cand])
    fits = np.array([rewrite(int(w)) is not None for w in words[cand]], dtype=bool)
    in_data = data[cand] if data is not None else np.zeros(len(cand), dtype=bool)
    plausible = left | right | prologue
    return (cand[fits & ~in_data], cand[fits & in_data], cand[~fits], cand[fits & ~in_data & ~plausible])


LC_DATA_IN_CODE = 0x29


def data_in_code(buf, header, linkedit=None):
    """The data-in-code entries of the Mach-O whose load commands are at buf[header:], as (offset, end) from its header.

    linkedit: a function (dataoff, size) -> bytes for images whose LINKEDIT is not at header + dataoff (shared caches,
    filesets); by default the entries are read at header + dataoff (an on-disk slice). An entry is u32 offset, u16 length,
    u16 kind (dyld's data_in_code_entry)."""
    import struct
    magic, _, _, _, ncmds, sizeofcmds = struct.unpack_from('<IiIIII', buf, header)
    if magic != 0xFEEDFACF:
        return []
    off, out = header + 32, []
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', buf, off)
        if size < 8:
            break
        if cmd == LC_DATA_IN_CODE:
            dataoff, datasize = struct.unpack_from('<II', buf, off + 8)
            raw = linkedit(dataoff, datasize) if linkedit else bytes(buf[header + dataoff:header + dataoff + datasize])
            for i in range(0, len(raw) // 8 * 8, 8):
                o, length, kind = struct.unpack_from('<IHH', raw, i)
                if length:
                    out.append((o, o + length))
        off += size
    return out


def data_mask(count, start, regions):
    """A bool per word of the count words at byte position start: True where a word overlaps one of regions (same units)."""
    mask = np.zeros(count, dtype=bool)
    end = start + 4 * count
    for a, b in regions:
        if b <= start or a >= end:
            continue
        i, j = max(0, (a - start) // 4), min(count, (b - start + 3) // 4)
        mask[i:j] = True
    return mask
