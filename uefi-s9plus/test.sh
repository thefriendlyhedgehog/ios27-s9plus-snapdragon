#!/bin/bash
# Boot the UEFI image from U-Boot's fastboot (RAM only, nothing written).
# On the phone: hold Vol Down through Samsung's warning screen, pick Fastboot.
#   uefi-s9plus/test.sh [image]
# The DT given to bootm is the mainline S9+ one; UEFI ignores it. U-Boot's
# USB controller is soft-reset first (dwc3 DCTL), so it doesn't keep running
# into UEFI and DMA into memory UEFI now owns.
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
IMG=${1:-$S/out/Mu-star2qlte.img}
fastboot stage "$S/fastboot-uefi.env"
fastboot oem run:'env import -t ${fastboot_addr_r}'
fastboot stage "$S/star2qltePkg/FdtBlob/sdm845-samsung-star2qlte.dtb"
fastboot oem run:'cp.b ${fastboot_addr_r} ${fdt_addr_r} 0x100000'
# The link drops when U-Boot resets the controller, so fastboot reports an
# error at the end; that's expected.
fastboot boot "$IMG" || true
