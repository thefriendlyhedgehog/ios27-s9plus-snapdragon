#!/usr/bin/env python3
"""Fit the tree's copy of UniXNU's ArmCpu (drivers/ArmCpu/ArmCpu.cpp) to SDM845's virtual timer.

ArmCpu takes the EL1 virtual timer as INTID 27, the SBSA's PPI 11: it enables that PPI in the boot
CPU's redistributor and passes INTID 27 to rtclock_intr. SDM845 wires the virtual timer to PPI 3,
INTID 19 (mainline sdm845.dtsi, the arm,armv8-timer node: PPIs 1, 2, 3, 0 for the secure physical,
non-secure physical, virtual and hypervisor timers). So XNU's deadlines fired (CNTV_CTL ISTATUS
set) and stayed pending in GICR_ISPENDR0 bit 19, ArmCpu took no timer interrupt, and no timed wait
ever returned (m3-sched5/6, README milestone 3).

This enables INTID 19 as well and treats it as the timer. The tree's drivers/ArmCpu is a symlink
to UniXNU's checkout (S9+/UniXNU/drivers/ArmCpu), which this must not change, and UniXNU's tree
assembly expects that symlink at every step. So board.toml [kernel] archives runs this twice:

    patch-armcpu-sdm845.py            before component:ArmCpu: the symlink becomes a patched copy
    patch-armcpu-sdm845.py --restore  after it: the copy goes and the symlink comes back
"""
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
tree_copy = ROOT / 'drivers/ArmCpu'
marker = tree_copy / '.s9-upstream'           # in the copy: the symlink's target

if sys.argv[1:] == ['--restore']:
    if not tree_copy.is_symlink():
        upstream = Path(marker.read_text().strip())
        shutil.rmtree(tree_copy)
        tree_copy.symlink_to(upstream)
    print(f'ArmCpu: {tree_copy} -> {tree_copy.resolve()}')
    raise SystemExit(0)

if tree_copy.is_symlink():
    upstream = tree_copy.resolve()
    tree_copy.unlink()
    shutil.copytree(upstream, tree_copy, ignore=shutil.ignore_patterns('.git'))
    marker.write_text(f'{upstream}\n')
source = tree_copy / 'ArmCpu.cpp'
EDITS = [
    ('static const uint32_t kSgiPpiEnable = 0xffffU | (1U << 27);',
     'static const uint32_t kSgiPpiEnable = 0xffffU | (1U << 27) | (1U << 19);  '
     '// S9+ (patch-armcpu-sdm845.py): and SDM845\'s virtual timer, INTID 19'),
    ('    if ((id & 0xffffff) == 27) {',
     '    if ((id & 0xffffff) == 27 || (id & 0xffffff) == 19) {  // S9+: SDM845\'s virtual timer is INTID 19'),
    # The board's per-core tick hook (Sdm845GpuProbe.cpp's stuck-core sampler, s9stuck): called on every timer interrupt with the
    # core and whether that interrupt ended an idle period, in interrupt context, with the interrupted state in cpu_int_state
    ('volatile uint32_t armcpu_core_timer[8], armcpu_core_sgi[8];',
     'volatile uint32_t armcpu_core_timer[8], armcpu_core_sgi[8];\n'
     'void (*armcpu_tick_hook) (unsigned, bool);   // S9+ (patch-armcpu-sdm845.py): the board\'s per-core tick sampler'),
    ('      timerTaken (core, core.wakeOpen != 0);\n      wokenBy (core, 0);',
     '      timerTaken (core, core.wakeOpen != 0);\n'
     '      if (armcpu_tick_hook != nullptr) { armcpu_tick_hook (logicalId & 7, core.wakeOpen != 0); }  // S9+: before wokenBy clears it\n'
     '      wokenBy (core, 0);'),
]

text = source.read_text()
changed = False
for old, new in EDITS:
    if new in text:
        continue
    if text.count(old) != 1:
        raise SystemExit(f'{source}: expected one "{old.strip()}"; ArmCpu changed, revisit this script')
    text = text.replace(old, new)
    changed = True
if changed:
    source.write_text(text)
print(f'ArmCpu: virtual timer INTID 19 and the tick hook {"patched into" if changed else "already in"} {source}')
