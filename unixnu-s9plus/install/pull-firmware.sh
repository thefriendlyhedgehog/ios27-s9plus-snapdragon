#!/bin/bash
# Copy the phone's own firmware that the kernel build packs in, into out/firmware (git-ignored; never commit it: it is
# Samsung's and Qualcomm's, and the sensor registry holds this phone's calibration). Without it the build still succeeds,
# but with empty blobs: no GPU (GMU, SQE and zap firmware), no light sensor (the SLPI's registry and configs) and no
# Bluetooth patch file.
# It also makes cam/imx320.h, imx345.h and s5k3m3.h next to OUT, the front, rear and telephoto camera sensors' register lists, from the vendor's own files.
# It also lays out the Wi-Fi firmware for iOS in wifi/fw-put next to OUT, which make-p30.sh puts on #30. That holds a MAC address.
#
#   ANDROID_SERIAL=<the S9+'s adb serial> install/pull-firmware.sh [OUT]     (OUT defaults to out/firmware;
#                                                   serial.local serves instead of ANDROID_SERIAL)
#
# Run from unixnu-s9plus with Lineage booted and Developer options -> Rooted debugging on: /mnt/vendor/persist needs adb root.
# It ends with adb unroot. Reads only; nothing on the phone changes.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
. "$here/serial.sh"
out=${1:-$here/out/firmware}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"; adb unroot >/dev/null 2>&1 || true' EXIT

adb root >/dev/null
adb wait-for-device
for _ in $(seq 20); do [ "$(adb shell id -u 2>/dev/null | tr -d '\r')" = 0 ] && break; sleep 1; done
[ "$(adb shell id -u | tr -d '\r')" = 0 ] || { echo "adb root didn't take: turn on Rooted debugging" >&2; exit 1; }

# The GPU: the GMU and SQE microcode, and the signed zap shader split as Android keeps it (.mdt + .b00-.b02)
adb pull /vendor/firmware/a630_gmu.bin /vendor/firmware/a630_sqe.fw "$tmp/" >/dev/null
for f in a630_zap.mdt a630_zap.b00 a630_zap.b01 a630_zap.b02; do adb pull "/vendor/firmware_mnt/image/$f" "$tmp/" >/dev/null; done
python3 "$here/../linux-s9plus/pil-squash.py" "$tmp/a630_zap.mdt" "$tmp/a630_zap.mbn"
# The SLPI's sensor registry and configs, which the kernel serves to the SLPI over FastRPC (Sdm845Slpi.cpp)
adb pull /mnt/vendor/persist/sensors "$tmp/sensors" >/dev/null
adb pull /vendor/etc/sensors "$tmp/vendor-sensors" >/dev/null
# Bluetooth: the BCM4361's patch file for the Murata module (Sdm845Bluetooth.cpp downloads it; Linux uses the same one)
adb pull /vendor/firmware/bcm4361B2_murata.hcd "$tmp/" >/dev/null
# Wi-Fi: the BCM4361's image, NVRAM and CLM blob, as Sdm845Wifi.cpp reads them from /private/var/s9dev/firmware
mkdir "$tmp/wifi"
for f in bcmdhd_sta.bin_b2 nvram.txt_murata_r041_b2 bcmdhd_clm.blob; do adb pull "/vendor/etc/wifi/$f" "$tmp/wifi/" >/dev/null; done
python3 "$here/UniXNU-star2qlte/scripts/make-wifi-fw.py" "$tmp/wifi" "$(dirname "$out")/wifi/fw-put" >/dev/null

# The front, the main rear and the telephoto camera: their sensors' register lists, for Sdm845Camera.cpp. A build without them can only read the sensors' IDs.
cam=$(dirname "$out")/cam
mkdir -p "$cam"
for f in 1_imx320 0_imx345 3_s5k3m3; do
  adb pull "/vendor/lib/camera/com.qti.sensormodule.$f.bin" "$cam/" >/dev/null
  python3 "$here/experiments/camera/sensormodule.py" "$cam/com.qti.sensormodule.$f.bin" "$cam/${f#*_}.h" >/dev/null
done

mkdir -p "$out"
rm -rf "$out/sensors" "$out/vendor-sensors"
mv "$tmp"/a630_* "$tmp"/bcm4361B2_murata.hcd "$tmp/sensors" "$tmp/vendor-sensors" "$out/"
echo "$out: GPU firmware ($(cd "$out" && ls a630_* bcm4361B2_murata.hcd | tr '\n' ' ')), $(find "$out/sensors" "$out/vendor-sensors" -type f | wc -l | tr -d ' ') sensor files; Wi-Fi firmware in $(dirname "$out")/wifi/fw-put; camera lists in $cam"
