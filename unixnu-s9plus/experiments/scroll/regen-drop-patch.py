#!/usr/bin/env python3
"""Rewrites UniXNU/patches/mesa/turnip-gmem-drop-unwritten.patch from UniXNU/.cache/mesa-work.

The patch's "before" side is the pinned Mesa commit with every earlier patch in scripts/data/adreno-compiler-inputs.json
applied; its "after" side is .cache/mesa-work with every later patch reversed. Needs no scratch copy (a Mac restart cleared
the one the patch used to be diffed from, 2026-12-18). Run it after editing the patch's files in .cache/mesa-work.
"""
import json
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3] / 'UniXNU'
SRC = ROOT / '.cache/mesa-work'
ME = 'patches/mesa/turnip-gmem-drop-unwritten.patch'
FILES = ['src/freedreno/vulkan/' + f for f in
         'tu_clear_blit.cc tu_cmd_buffer.cc tu_cmd_buffer.h tu_pass.cc tu_pass.h tu_pipeline.cc tu_pipeline.h '
         'tu_shader.cc tu_shader.h'.split()]
HEADER = '''From: UniXNU
Subject: [PATCH] turnip: leave out of GMEM the colour attachments a pass never writes

Core Animation binds a BGRA8 target and two scratch targets (RGBA16F, R32F) to its passes, and most passes write only
the first; the scratch targets took 12 of every pixel's 16 bytes of GMEM (69 bins where 18 hold the pass). At the end of
a one-subpass pass, tu_gmem_drop_unwritten renders a copy of the pass with the unwritten attachments out of GMEM, their
clears and loads skipped (patchable CP_NOP headers), the input attachment descriptors repatched to the new tile pitch,
and the tiling recomputed. MRT counts come from blend notes kept per pipeline (tu_blend_note). TU_GMEM_DROP_INPUTS
(the plugin's m2v-gmemdrop=N) picks the mode: 5 (full-screen passes only) is the everyday one, 6 adds loaded, unwritten
attachments, and 7 is 5 plus a drop decided when the pass begins from the pass's own history (tu_gmem_drop_predict), so
a kept attachment's GMEM offset may move; a wrong guess renders that pass in sysmem.
---
'''


def main():
    pins = json.loads((ROOT / 'scripts/data/adreno-compiler-inputs.json').read_text())
    patches = pins['patches']
    k = patches.index(ME)
    inc = sum((['--include', f] for f in FILES), [])
    with tempfile.TemporaryDirectory(dir=ROOT / '.cache') as d:
        d = pathlib.Path(d)
        a, b = d / 'a', d / 'b'
        for f in FILES:
            for t in (a, b):
                (t / f).parent.mkdir(parents=True, exist_ok=True)
            (a / f).write_bytes(subprocess.check_output(['git', '-C', str(SRC), 'show', 'HEAD:' + f]))
            (b / f).write_bytes((SRC / f).read_bytes())
        for t in (a, b):
            subprocess.run(['git', 'init', '-q', str(t)], check=True)
        for p in patches[:k]:
            subprocess.run(['git', 'apply', *inc, str(ROOT / p)], cwd=a, check=True)
        for p in reversed(patches[k + 1:]):
            subprocess.run(['git', 'apply', '--reverse', *inc, str(ROOT / p)], cwd=b, check=True)
        out = [HEADER]
        for f in FILES:
            diff = subprocess.run(['diff', '-u', 'a/' + f, 'b/' + f], cwd=d, capture_output=True, text=True).stdout
            if diff:
                out.append(f'diff --git a/{f} b/{f}\n' + diff)
    if len(out) < 2:
        sys.exit('no changes found: the patch is left as it is')
    (ROOT / ME).write_text(''.join(out))
    print(ROOT / ME, sum(s.count('\n@@') for s in out), 'hunks')


if __name__ == '__main__':
    main()
