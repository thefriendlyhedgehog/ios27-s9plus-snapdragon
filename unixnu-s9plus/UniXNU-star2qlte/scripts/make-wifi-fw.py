#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Lays out Samsung's BCM4361 files for Sdm845Wifi.cpp (s9wifi=4), as brcmfmac would read them:
#   make-wifi-fw.py FW_DIR OUT_DIR
# FW_DIR holds Lineage's /vendor/etc/wifi/ bcmdhd_sta.bin_b2, nvram.txt_murata_r041_b2 and bcmdhd_clm.blob (adb pull).
# OUT_DIR gets brcmfmac4361-pcie.bin (the image, unchanged), brcmfmac4361-pcie.nvram (the NVRAM text stripped to brcmfmac's
# binary form: brcmf_fw_nvram_strip, NUL-separated key=value entries, NUL-padded to 4 bytes, then the length token) and
# brcmfmac4361-pcie.clm_blob, for data-put.sh OUT_DIR s9dev/firmware. Prints sizes and the token only, never NVRAM values (it holds
# a MAC address). Samsung's files stay out of git (out/ is ignored).
import pathlib
import re
import shutil
import struct
import sys

src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
dst.mkdir(parents=True, exist_ok=True)
shutil.copyfile(src / 'bcmdhd_sta.bin_b2', dst / 'brcmfmac4361-pcie.bin')
shutil.copyfile(src / 'bcmdhd_clm.blob', dst / 'brcmfmac4361-pcie.clm_blob')

entries = []
for raw in (src / 'nvram.txt_murata_r041_b2').read_bytes().split(b'\n'):
    line = raw.split(b'#', 1)[0].strip()
    if not line:
        continue
    m = re.fullmatch(rb'([A-Za-z0-9_/.\[\]-]+)=(.*)', line)
    if not m:
        sys.exit(f'unparsed NVRAM line (key not shown): {len(line)} bytes')
    if m.group(1).startswith(b'pcie/') or m.group(1) == b'devpath':
        sys.exit('multi-board NVRAM (pcie/ or devpath entries): not handled')
    entries.append(m.group(1) + b'=' + m.group(2).rstrip())
keys = {e.split(b'=', 1)[0] for e in entries}
if b'boardrev' not in keys:
    entries.append(b'boardrev=0xff')   # as brcmfmac adds
blob = b''.join(e + b'\0' for e in entries)
length = (len(blob) + 1 + 3) & ~3
blob = blob.ljust(length, b'\0')
words = length // 4
token = ((~words & 0xffff) << 16) | (words & 0xffff)
blob += struct.pack('<I', token)
(dst / 'brcmfmac4361-pcie.nvram').write_bytes(blob)
for f in sorted(dst.iterdir()):
    print(f'{f.name}: {f.stat().st_size} bytes')
print(f'nvram: {len(entries)} entries, token {token:#010x}')
