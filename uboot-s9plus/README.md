# The phone and U-Boot

Mainline U-Boot as the bootloader of the Galaxy S9+ (SM-G965U1), and how it got working. "OrangeFox" is the custom recovery used here.

## The phone

| | |
|---|---|
| Model | SM-G965U1 (US Snapdragon), codename `star2qlte` / `star2qlteue` |
| SoC / RAM | SDM845, 6 GiB (two banks: `0x80000000`+3 GiB, `0x140000000`+0xbd5c0000) |
| Board | Rev14, `qcom,msm-id = <0x141 0x20001>`, `qcom,board-id = <8 0xe>` |
| Storage | UFS, Toshiba THGAF4G9N4LBAIRA (LUN0 59.5 GB, LUN1/2 4 MB, LUN3 60 MB) |
| Bootloader | `G965U1UES9FUB1`, reports unlocked (`ro.boot.flash.locked=0`, orange state) |
| OS | Unofficial LineageOS 20 (sdm845-samsung), kernel 4.9, Magisk root, `/data` unencrypted |
| Panel | `ss_dsi_panel_S6E3HA8_AMB622NP01_WQHD`, 1440x2960, splash framebuffer at `0x9d400000` |

Hardware details captured from the running phone are in `hwinfo/` (gitignored: it holds serials).

## Safety rules

- **Never flash stock firmware with a BL/AP bootloader.** The unlock depends on the bootloader that's on the phone now. Only ever write `boot`, `recovery` or OS partitions.
- The primary boot chain (PBL → XBL → ABL) is signed and fused; it can't be replaced. Download Mode lives inside ABL, so nothing written to `boot` or `recovery` can take it away.
- `backups/` (gitignored) holds the `efs` image (IMEI), the original Lineage boot image and the old TWRP recovery image.

## Boot chain now

```
PBL → XBL → ABL (Samsung) ─┬─ BOOT partition ─→ U-Boot ─┬─ (default)  default_os  /cache/uboot/os/<name>/boot.img
                           │                            ├─ Vol Up     recovery    RECOVERY partition
                           │                            └─ Vol Down   menu: each OS in /cache/uboot/os, recovery,
                           │                                          Linux from microSD, fastboot, USB mass
                           │                                          storage, serial gadget, shell…
                           ├─ Vol Up + Bixby + Power ──→ RECOVERY partition directly (ABL)
                           └─ Vol Down + Bixby + Power ─→ Download Mode (Heimdall)
```

Button timing: the U-Boot keys (Vol Up / Vol Down alone) are read once, while U-Boot loads, after Samsung's warning screen. Press during the warning screen and let go when it changes: Vol Down is also the menu's "down" key, and the menu starts on the first OS. In the menu, Vol Up/Down move and Power selects.

## U-Boot

### Layout

- `u-boot/`: upstream U-Boot checkout at `8649a54d301a` (2026-10-24), gitignored.
- `uboot-s9plus/patches/`: everything changed in U-Boot, as eleven patches:
  1. `0001` framebuffer "debug UART" + initcall/probe trace (only built with `DEBUG=1`)
  2. `0002` PM8998 LDOs for the RPMh regulator driver (ported from Linux)
  3. `0003` QUSB2 PHY enables its `vdd`/`vdda-pll`/`vdda-phy-dpdm` supplies
  4. `0004` dwc3 Qualcomm glue finds `qcom,select-utmi-as-pipe-clk` on the dwc3 child node
  5. `0005` S9+ environment (boot menu, Android booting, microSD) and config fragment
  6. `0006` RPMh regulators: don't warn when a DT leaves out an LDO's (optional) parent supply. The S9 DT has no `vdd-l20-l24` and similar, so starting fastboot printed `Failed to get supply regulator … for ldo24: -2`.
  7. `0007` PM8998 SMPS1–13 for the RPMh regulator driver (ported from Linux). LDO5 and LDO12 are fed by SMPS7 and SMPS5; without these, starting fastboot printed `… for ldo5: -19` and `… for ldo12: -19`.
  8. `0008` `fdt set`: refuse values bigger than its 1024-byte buffer. The string branch `strcpy`d every argument into it unchecked; a 1.7 KB value overwrote U-Boot's static data, broke the working DT and, in one session, UFS reads.
  9. `0009` `abldtb`: build the DT ABL would build for a downstream kernel, and take the kernel arguments from ABL's (see "Booting Android from U-Boot").
  10. `0010` `osmenu`: fill the boot menu with one entry per OS directory, followed by fixed entries `menu_0`, `menu_1`, … (see "Several OSes").
  11. `0011` SDM845 pinctrl: the `qup14` function (mux 2 on gpio33/34), so `i2c14` reaches the MAX77705. Without it every transfer timed out (-110).
- `uboot-s9plus/sdm845-samsung-star2qlte.dts`: S9+ device tree, the upstream S9 (`starqltechn`) tree plus the RAM banks.
- `uboot-s9plus/payload_mock.dts`: the bare DTB that Samsung's ABL sees (see "How it's packed").
- `uboot-s9plus/build.sh`: builds everything on macOS and packs `out/u-boot-star2qlte-boot.img`.
- `uboot-s9plus/mkbootimg_v1.py`: boot image v1 packer using the stock image's addresses.
- `uboot-s9plus/canary/canary.S`: 120-byte red-screen test payload.
- `uboot-s9plus/android/install.sh`: installs an Android boot image as an OS in `/cache/uboot/os/<name>`.

### Building (macOS)

```bash
brew install aarch64-elf-gcc aarch64-elf-binutils dtc gnu-sed make bison bash coreutils openssl@3 gnutls
git clone https://github.com/u-boot/u-boot.git u-boot
git -C u-boot checkout 8649a54d301a
(cd u-boot && git apply ../uboot-s9plus/patches/*.patch)
uboot-s9plus/build.sh            # normal build
DEBUG=1 uboot-s9plus/build.sh    # with the on-screen early console and trace
```

`build.sh` refuses to continue if the config fragments didn't merge (see bug 1 below).

### How it's packed

Same idea as postmarketOS's `samsung-starqltechn`: ABL boots the image like a kernel.

- `kernel` = gzip(`u-boot.bin` with the S9+ DT built in) + `payload_mock.dtb` appended.
- The mock DTB has no `msm-id`/`board-id`, so ABL picks it without trying to apply `dtbo` overlays, fills in `/memory`, and passes it on. U-Boot prefers its built-in DT.
- Boot image header v1, base 0, kernel `0x8000`, ramdisk `0x2000000`, tags `0x1e00000`, page 4096, an empty gzipped cpio as the ramdisk. All copied from the stock boot image.

### Flashing

From Download Mode (Vol Down + Bixby + Power, then Vol Up):

```bash
heimdall flash --BOOT uboot-s9plus/out/u-boot-star2qlte-boot.img
```

From a rooted Android, `dd` the image to `/dev/block/by-name/boot` and read it back to check the hash.

To go back to stock Lineage booting: flash `backups/lineage-boot-working.img` to `BOOT` the same way.

### Booting Android from U-Boot

ABL normally hands the kernel two things U-Boot has to recreate:

- **The device tree.** U-Boot builds it the way ABL does (`abldtb`, patch 0009), so a new kernel brings its own DT:
  1. `abldtb init` (in `preboot`, before anything is loaded over it) reads `/chosen/bootargs` from the DT ABL passed U-Boot, which gives `abl_bootargs` and the board revision (`androidboot.revision=14`).
  2. `abldtb select` takes the SoC id and version from SMEM socinfo (`0x141`, `0x20001`) and the platform type (`8`). It then finds the DTB appended to the boot image's kernel whose `qcom,msm-id` and `qcom,board-id` match (`<0x141 0x20001>`, `<8 14>`). The appended DTBs start at whatever byte the gzip stream ends on, and libfdt refuses unaligned trees, so each candidate is checked from an aligned copy.
  3. `android_dt_fixups` deletes what Samsung's ABL deletes (`modem_shared_mem_region@BA000000`, `sec_debug_region@0`, `/soc/qcom,memshare`) and sets `kaslr-seed = <0 0>` as ABL does. Without the zero seed, `bootm` would inject a random one and switch on KASLR (`CONFIG_RANDOMIZE_BASE=y`), which this kernel has never run with. `bootm` fills in `/memory` and `/chosen` like ABL.
  4. The result matches ABL's DT except for the initrd address, U-Boot's own `/chosen` additions, and `/soc/sec_hw_param` (DDR and board data only ABL measures, used by Samsung's hardware-parameter logging driver). Its `/chosen/u-boot,abldtb-model` and `u-boot,abldtb-ids` record what was picked, which also tells a boot through U-Boot from one where ABL loaded RECOVERY directly (that DT has `sec_hw_param` and no `u-boot,` properties). Tested on both U-Boot paths: Lineage autoboot and the menu's Recovery into OrangeFox (`ro.boot.boot_recovery=1`, `/data` and `/cache` mounted).
  5. If no DTB matches, U-Boot uses the OS's `saved.dtb` (recovery uses the default OS's), a saved copy of `/sys/firmware/fdt` from a boot by ABL.

  The `dtbo` partition on this phone is all zeros, so ABL applies no overlay and neither does U-Boot.
- **About 60 extra arguments** (`androidboot.bootdevice`, `msm_drm.dsi_display0`, serials, Samsung `sec_*` reservations…). ABL gives U-Boot the same ones it gives Android, so `abldtb init` takes them live from ABL's bootargs as `android_args`, minus `androidboot.boot_recovery=0`. The boot command appends `androidboot.boot_recovery=0` or `1`; Android's init keeps the first value of a `ro.boot.*` property, so the token is removed rather than overridden. Some values change from boot to boot (`charging_mode`, `batt_temp`, `fg_reset`), which a saved copy would freeze. `/cache/uboot/android.env` is used only if ABL passed no bootargs. The boot image's own command line is appended by U-Boot as usual.

  The whole command line comes to about 2,000 of the kernel's 2,048 characters, so there's little room to add arguments. ABL sometimes puts `rcupdate.rcu_expedited=1` first (it was there when U-Boot's arguments were first captured, missing in the first live boot); it only speeds up boot, and Android sets `rcu_expedited` back to 0 once booted.

Each OS's boot image is `/cache/uboot/os/<name>/boot.img` (see "Several OSes"). Recovery is read raw from the `RECOVERY` partition, so flashing a recovery the normal way still works. Both use `bootm ${loadaddr} ${loadaddr} ${fdt_addr_r}`; `ANDROID_BOOT_IMAGE_IGNORE_BLOB_ADDR` makes U-Boot ignore Samsung's base-0 load addresses.

The U-Boot image must carry the same OS version and patch level as the ROM's boot image (see bug 7). After flashing a ROM with a newer patch level, rebuild with `OS_VERSION=… OS_PATCH_LEVEL=… uboot-s9plus/build.sh`.

### Several OSes

U-Boot boots whatever is in `/cache/uboot` on the cache partition (ext4, 600 MB):

```
/cache/uboot/
├── uboot.env          optional overrides, e.g. default_os=<name> (imported at boot)
├── android.env        fallback kernel arguments, used only if ABL passed none
└── os/
    └── lineage/
        ├── boot.img   the ROM's boot image (kernel with appended DTBs + ramdisk)
        └── saved.dtb  optional fallback DT, a copy of /sys/firmware/fdt from a boot by ABL
```

- **Menu:** `osmenu` (patch 0010) adds an entry for every directory in `os/` holding a `boot.img`, named after the directory, sorted by name. Picking one sets `os` and runs `boot_os`. The fixed entries (`menu_0`…`menu_9`: recovery, microSD, fastboot…) follow, and stay if `/cache` can't be read.
- **Autoboot:** `default_os` (built in as `lineage`; `uboot.env` can change it).
- **Adding an Android ROM** needs no U-Boot rebuild:

  ```bash
  uboot-s9plus/android/install.sh path/to/boot.img [name] [saved.dtb]
  ```

  `name` defaults to `lineage`. It works over adb from OrangeFox, or from Android with root. A partition dump can be trimmed to the size in its header; Lineage's 64 MB dump is 27.7 MB of image.
- **Kept across wipes:** OrangeFox copies `/cache/uboot` to RAM before any wipe or format of `/cache` and puts it back (see OrangeFox). A ROM zip that formats `/cache` itself would still remove it.
- **Only one Android ROM's data at a time:** every Android ROM uses the same `system`, `vendor` and `userdata` partitions, so the extra entries are for kernels and for ROMs installed in turn, not ROMs side by side.
- **Keymaster:** ABL reports the OS version and patch level of *U-Boot's* header to Keymaster before U-Boot runs, so all Android ROMs boot under one value (see bug 7). Lower than a ROM's own level, that ROM's keys count as rolled back; higher, its keys are upgraded on first boot and it can then only boot through U-Boot. Untested with a second ROM.
- **The menu entry for an OS** is the same command autoboot uses, `setenv os <name>; run boot_os`. Tested from the menu and from fastboot (`fastboot oem run:'setenv os lineage; run boot_os'`).

### Linux from microSD

Menu → "Linux from microSD" runs `bootflow scan -lb mmc`: U-Boot's standard boot looks on the card for `extlinux/extlinux.conf` or an EFI bootloader (`EFI/BOOT/BOOTAA64.EFI`) and boots the first it finds. That suits mainline Linux distributions; their root filesystem goes on the card too. The S9 device tree enables the slot (`sdhc_2`, card detect on GPIO 126, `vmmc` from LDO21), and U-Boot has the `sdhci-msm` driver. Untested: no card has been in the phone yet.

### Fastboot

Menu → Fastboot. Works for `getvar`, `oem run:<u-boot command>` (output shows on the phone screen), `stage` and `boot` (RAM-only boot of a boot image; set `fastboot_bootcmd` first to pass the DTB). There's no UFS write support in U-Boot fastboot, so `flash` doesn't work on internal storage. Don't use `fastboot oem console`: it floods with `not queued to ep1in-bulk`.

Fastboot also works after a warm reboot from Lineage (since 2026-10-29). Samsung's kernel opens the MAX77705's USB data switch at every shutdown or reboot (see "The freeze", 3), so `preboot` runs `usb_switch`. It writes Samsung's opcode `0x06` with `0x09` (USB) over `i2c14` to the USB-C controller at `0x25`, and every later stage gets a connected port. `run usb_switch_read` prints the switch: `05 09` is USB, `05 3f` is open. Tested by chainloading the new build from the installed U-Boot after `adb reboot`: the Mac listed fastboot 12 s later, and the switch read `05 09`.

To go from fastboot to OrangeFox, run `fastboot oem run:"mw.l 0x0a60c704 0x40000000; run boot_recovery"`. That soft-resets the USB controller (dwc3 `DCTL`), then boots recovery. The fastboot client reports an error when the link drops; that's expected.

Test a Lineage boot without writing anything:

```bash
cd uboot-s9plus/android
fastboot stage fastboot-test.env && fastboot oem run:'env import -t ${fastboot_addr_r}'
fastboot stage lineage.dtb && fastboot oem run:'cp.b ${fastboot_addr_r} ${fdt_addr_r} 0x100000'
fastboot boot ../../backups/lineage-boot-working.img
```

## Bring-up log

Each step, what went wrong and how it was found. Fixed in the order below.

1. **Bootloop right after Samsung's "kernel" warning.** A 120-byte canary that paints the framebuffer red stayed red: ABL hands control over fine and no watchdog is armed. The real cause was the build. `merge_config.sh` needs GNU `cp -T` and bash 5; on macOS it failed silently, so `qcom-phone.config` never merged. That left `REQUIRE_SERIAL_CONSOLE=y` (panic: no serial) and `PANIC_HANG` off (panic → reset). `build.sh` now uses GNU tools and checks the result.
2. **Hang on the Samsung screen with nothing printed.** There's no serial port, so `0001` adds a framebuffer debug UART. It draws text into ABL's still-scanned-out splash buffer from the first line of `board_init_f`, survives relocation (cursor kept in `.data`, glyphs flushed out of cache, framebuffer mapped), and stops when the video console probes. With initcall and device-probe tracing, the last line on screen shows where it stops.
3. **Hang at `reserve_board`.** With an empty `/memory` node U-Boot reads RAM from the SMEM table, which includes the top ~42 MiB below `0x200000000` that Samsung's hypervisor/TrustZone keep. U-Boot placed itself there and froze on the first write. Fix: give the DT ABL's exact banks.
4. **Fastboot: `failed to enable ep0out` (-110), part 1.** U-Boot's RPMh regulator driver didn't know PM8998, and the QUSB2 PHY driver never enabled its supplies (ABL leaves them off on a normal boot). Fixed by `0002` and `0003`, but USB still timed out.
5. **Fastboot, part 2.** A register dump printed on the debug console showed power, PLL lock, GDSC and all clocks fine, with `DEPCMD0 = 0x401` (SETEPCONFIG stuck). U-Boot's USB 2.0-only fixup writes `qcom,select-utmi-as-pipe-clk` to the `snps,dwc3` child, but the Qualcomm glue only read it from the glue node. On non-flattened DTs like SDM845 the PIPE clock is never switched to UTMI, so the core waits for a USB3 clock forever. Fixed by `0004`.
6. **Booting Android.** Done by giving U-Boot ABL's DT and arguments (see above). Tested first from RAM via `fastboot boot`, then made the default. All three paths work on the phone: Lineage autoboot, Vol Up into the old TWRP (with Lineage's DT), and the Vol Down menu.

7. **Lineage reboot loop a few boots later.** Android reached `boot_completed`, then system_server crashed every ~10 s in LockSettingsService: `Invalid key blob` (Keymaster `-33`, `INVALID_KEY_BLOB`), ending in a shutdown. ABL reports the OS version and patch level of the image *it* loads to Keymaster, and the U-Boot image said `0.0.0` / `2000-00`. Against keys made under Lineage's `13.0.0` / `2023-09`, that's a rollback, so Keymaster refuses them. `build.sh` now stamps the U-Boot image with the ROM's values (`OS_VERSION`, `OS_PATCH_LEVEL`). Keep them equal to the ROM's: higher would upgrade the keys and stop the ROM from booting without U-Boot.
8. **Building the DT in U-Boot, first try: Lineage didn't boot.** Two bugs. `abldtb` found no DTBs, because `fdt_check_header` returns `FDT_ERR_ALIGNMENT` for trees at odd addresses, and the appended DTBs start at offset 14549485. The fallback to the saved DT then failed too: a debug note with ABL's 1.7 KB bootargs overflowed `fdt set`'s 1024-byte buffer (patch 0008), corrupting U-Boot's memory, so the DT step failed and the boot dropped to the menu. Found by reading U-Boot's state over fastboot (`setenv fastboot.<name> …`, then `fastboot getvar <name>`; commands are limited to 64 characters, so longer ones go in a staged env file and are run with `run`) and by compiling the command's search loop on the Mac against U-Boot's own libfdt.

`0002`–`0004` and `0006`–`0009` are generic SDM845/Qualcomm fixes that could go upstream; nothing has been posted.
