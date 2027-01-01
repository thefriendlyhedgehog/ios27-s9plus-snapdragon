# iOS through UniXNU on the S9+ (scope)

Milestones 0 and 1 are done (2026-10-29). Both repositories exist here (`UniXNU-sdm845-common`, `UniXNU-star2qlte`), the kernel builds, and UniXNU's menu runs on the phone from the microSD card. XNU hasn't run yet. The rest of this file is the plan. It's scoped from UniXNU's porting guide (unixnu.com/porting), `UniXNU/UniXNU`, `UniXNU/UniXNU-sm8550-common` and the Surface Duo 2 port `none24smu/UniXNU-zeta`, as they stood on 2026-10-29, against the S9+'s mainline DT (`uefi-s9plus/star2qltePkg/FdtBlob`). Where the guide doesn't say something, this file says so instead of guessing.

## Booting by hand

iOS 27.2.1 (24B156, as iPhone12,1) is the only OS here. iPadOS 17.7.11 (21H461) was removed on 2026-11-28 (its partition #32
and its menu entries; git history keeps the rest). The entry is **`xnu-ios27`**, the default of UniXNU's menu. It feeds the
watchdog for `s9wdog` seconds (600 now) and then resets into Lineage, and a hang or panic resets it within about 30 s.

**From Lineage, with the buttons:**
1. Restart Lineage. Hold **Volume Down** while Samsung's warning screen is up and let go when it changes: U-Boot's menu opens.
2. Pick **`ipados`** (U-Boot's name for the UEFI entry; Volume Up/Down move, Power picks). It is Mu-Silicium UEFI, the image
   (`Mu-star2qlte-debug-dsdt.img`) the test runs use. Don't pick `uefi`, an older image without the log path S9Log uses.
3. rEFInd counts down 3 s to S9Diag: press a volume key to stop it, move to **`EFI\UniXNU\S9Log.efi`** (just after S9Diag)
   and press Power. Not `UniXNU.efi`, which skips the log.
4. UniXNU's menu waits 8 s, then boots `xnu-ios27`. Press Power to boot it now.

**From the Mac over adb, with no buttons:**

```bash
cd uefi-s9plus && WAIT=900 REFIND=S9Log ./once.sh out/Mu-star2qlte-debug-dsdt.img
```

Keep that terminal open: once the phone is back in Lineage, it removes `/cache/uboot/uboot.env` and `test/` and puts rEFInd's
default back on S9Diag. If you stop it first, remove those two by hand (root adb) and run `uefi-s9plus/card.sh default`.

**What to expect** (root79–root81): the Mac sees an iPhone on USB about 2 min 40 s after the restart, and it pairs with no
tap (`make-pair-record.py`, `pair-sync.py`). The Mac may offer a software update: click Not Now. The display shows iOS, but
touch is off for now (the HID dext and the System volume's hash mismatch, docs/ios26-27.md).

**The shell** (from `unixnu-s9plus/`), once the phone is on the Mac's USB: `./dev-ssh.sh` is root bash over USB (iproxy on port
2222). Changes on #30's Data and User volumes persist. A timed run is
`USB=1 END=1 ./timed-run.sh <name>` (OS and entry default to 24B156 and `xnu-ios27`; name the code ranges that match #30 with `CODE_RANGES=`); it runs the probe, pulls the crash reports,
frees space with `dev-clean.sh` and ends the boot.

**Back to Lineage:** `./dev-ssh.sh --end` (the watchdog resets the phone about 30 s later); with no shell, wait for `s9wdog`, or
hold **Power and Volume Down**. After a run that was cut short, run `./card.sh menu` to put the by-hand menu back.

## Where it sits

```
ABL ─→ U-Boot ─→ uefi-s9plus (Mu-Silicium) ─→ UniXNU.efi ─→ DarwinBoot ─→ XNU ─→ launchd
                 exists, boots Linux          menu, config,  Mach-O + ADT   4K pages,
                                              drivers, kits  handoff at EL1  plain arm64
```

UniXNU expects a Mu-Silicium `uefi-<device>`, and `uefi-s9plus` already is one. The iOS userland comes from a real IPSW (zeta uses iPhone18,2, iOS 26.5.2, 23F84), with the PAC signatures stripped and the kexts rebuilt for plain arm64. The S9+'s Kryo 385 is ARMv8.2 with no PAC, the same as zeta's SD888, so that part is the OS profile's job and isn't S9+ work. Every non-Apple port builds XNU with 4 KiB pages (`/xnu/four-k-page-tables`), so that isn't S9+ work either. Apple's files aren't redistributable, so the IPSW comes from the owner.

## Repositories

| Repository | Starts from | Contents |
|---|---|---|
| `UniXNU-sdm845-common` | `UniXNU-sm8550-common` | `soc.toml` (component selection), `dts/sdm845.dtsi` (from mainline's, nodes tagged with `unixnu,adt-name`), `configs/`, `patches/xnu/series`, `kits/Sdm845Platform/` (GMU, command DB and GPU SMMU operations, as `Sm8550Platform` has) |
| `UniXNU-star2qlte` | UniXNU's `examples/device` | `board.toml`, `feeds.toml` (pins the SoC repo), `configs/star2qlte_defconfig`, `dts/star2qlte.dts`, `proprietary-files.txt`, `porting.toml`, `AGENTS.md` |
| `uefi-s9plus` (existing) | | UniXNU's modules in the DSC/FDF (see "Firmware") |

zeta kept its SoC code in its own tree rather than in an `sm8350-common`. The guide's preferred split is a separate SoC repository, and it costs little.

## The S9+ against what UniXNU has

| Piece | S9+ (mainline DT) | UniXNU today | Work |
|---|---|---|---|
| CPUs | 8 cores: cpu0–3 Silver (A55), cpu4–7 Gold (A75); PSCI 1.0; timer 19.2 MHz | `ArmCpu`, `ArmDTPlatform`, generic | DTSI only. Tag cpu0–3 `E`, cpu4–7 `P` (`unixnu,cluster-type`), plus an AMP scheduler patch like sheng's `zzyf-sheng-amp.patch` |
| Interrupts | GICv3, distributor `0x17a00000`, redistributors `0x17a60000` | `arm,gic-v3` (the guide's example) | DTSI only |
| RAM | `0x80000000`–`0x1FD5BFFFF`, one contiguous range (`uefi-s9plus` "RAM"); the DT's memory node has size 0 for the bootloader to fill | one contiguous range, matching the UEFI memory map | Write the size out in the board DTS; copy the reserved regions from `uefi-s9plus`'s memory map |
| SMMU | `apps_smmu`, MMU-500 at `0x15000000` (UFS stream `0x100`); the GPU has its own at `0x5040000`, which is Qualcomm's SMMUv2, not an MMU-500 | `ArmSmmu4K`; SM8550's apps and GPU SMMUs are both MMU-500 | Probably reusable for `apps_smmu`. Check what Qualcomm's hypervisor owns on SDM845 (stage 2) against what `ArmSmmu4K` writes. The GPU's SMMUv2 needs its own check |
| Storage | UFS 2.x host at `0x1d84000`, ICE at `0x1d90000`, QMP PHY at `0x1d87000`, 2 lanes | `ShengUfs` (`NativeUfs`): adopts the firmware's UFS state, but with SM8550 clock offsets; zeta found they don't carry over to SM8350 | Port the adoption path with SDM845's GCC offsets. Qualcomm's `UFSDxe` in `uefi-s9plus` leaves the controller running, which is what adoption needs |
| Root volume | `userdata` is ext4 (Lineage) | `scripts/dual_sys/partition.py` carves `unixnu` from an F2FS `userdata` only | See "Root volume" |
| Display | Samsung S6E3HA8, DSI command mode, 1440x2960; GOP is ABL's splash framebuffer at `0x9D400000` (`SimpleFbDxe`) | `GopFramebuffer`: XNU draws into the GOP framebuffer with the CPU | Should work unchanged. Mainline's fbcon showed on this framebuffer after ExitBootServices until msm took over, so the panel keeps refreshing with no OS driver. Brightness (DCS `0x51` over DSI) comes later; ABL's level stays until then |
| Touch | Samsung S6SY761, GENI I2C at `0xa8c000`, address `0x48`, interrupt on TLMM 120; supplies from S2DOS05 ldo2/ldo3 (also on I2C) | `QcomGeniSpi` with `ShengNovatekTouch` only | New: a GENI I2C transport (the same QUP block in I2C mode) and an S6SY761 protocol driver. Mainline's `s6sy761.c` is small and already works on this phone. Publish contacts through `ShengHidInput`. The supplies stay on if nothing turns them off (Linux's regulator cleanup did that, not the hardware); check that UEFI leaves them on |
| Buttons | Power: PM8998 PON `pwrkey`; Volume Down: PON `resin`; Volume Up: PM8998 GPIO 6 | `ButtonProbe.cpp`; SPMI helpers in `BootResetCore.h` | Adapt the SPMI helpers to PM8998 |
| GPU | Adreno 630 (a6xx, first generation), GMU at `0x506a000`, own SMMU; `a630_sqe.fw`, `a630_gmu.bin` and `a630_zap.mbn` are already extracted for mainline (copies in `windows-s9plus/gpu/firmware`) | `Adreno740` kernel backend (a7xx) with `AdrenoMetal` over Turnip; the guide documents no CPU fallback | The biggest item: a new kernel backend for a6xx (GMU start, HFI, RPMh votes, bandwidth), with mainline's `a6xx_gpu.c`/`a6xx_gmu.c` as reference, which already starts the GPU on this phone. Turnip and ir3 already support a630 in userspace |
| Wi-Fi, Bluetooth, audio, modem | WCN3990, Samsung's audio, Qualcomm modem | zeta has none of them yet | Out of scope |
| Logs | No UART | serial, QR codes on screen, USB serial (zeta) | Use the pmsg ramoops area `RtLogDxe` already writes (`0xA13C0000`), read from Lineage with `pmsg-unpack.py`. Route UniXNU's and DarwinBoot's log there before handoff, then XNU's console. `RtLogDxe` already arms the APSS watchdog for non-Linux loaders, so a hang resets the phone by itself |
| Reset | PSCI `SYSTEM_RESET` | zeta uses PSCI too | None |

## Firmware

`uefi-s9plus` needs these in its DSC and FDF (`/porting/uefi-firmware`): `UniXNUPkg/Application/UniXNU`, `UniXNUPkg/Driver/UniXNUDxe`, `DarwinBootPkg/Driver/DarwinBoot`, `UniXNUPkg/Driver/UniXNURamDiskDxe`, `DiskIoDxe` and `Fat`, plus `HobLib`/`FdtLib`. The GOP, text input, file system and block I/O protocols it needs are all already there.

The payload (`\EFI\UniXNU\unixnu.toml`, the kernel, the ADT, the trust cache) is a FAT volume that ABL normally puts in RAM as the initrd. `UniXNURamDiskDxe` finds it through `/chosen/linux,initrd-start` in the FDT, and `uefi-s9plus` has no such handoff from U-Boot. It doesn't need one. `UniXNU.efi` reads `unixnu.toml` from the volume it was started from first, then from every other file system (`LoadConfig` in `package/UniXNUPkg/Library/UniXNULib/Config.c`, checked 2026-10-29). DarwinBoot reads the kernel, ADT and trust cache from the same volume. So the payload goes on the card's FAT ESP under `\EFI\UniXNU\`, rEFInd starts `UniXNU.efi` from there, and `UniXNURamDiskDxe` is left out. `card.sh update` can copy the payload's files there from the payload image the build writes. If no config is found, UniXNU falls back to a built-in one that lists other volumes' loaders, and says "config: none found" in its log.

## Root volume

zeta flashed its root image (22.3 GB) straight into `userdata`, wiping Android. The S9+ should keep Lineage, so the choices are:

1. **Carve `unixnu` from `userdata` on UFS** (recommended). This is the upstream layout and uses the UFS driver that's needed anyway. UniXNU's script only handles F2FS, so it needs a script of our own: shrink the ext4 offline from OrangeFox (`resize2fs`), then add the GPT entry. The phone allows it (read over adb on 2026-10-29, Lineage 20, `ro.product.device` `star2qlteue`):
   - LUN0 (`sda`) is 64 GB with 4096-byte blocks. `userdata` is `sda29`, the last partition, from sector `14209088` (512-byte units) for `110628536` sectors (56.6 GB), ending 264 sectors before the backup GPT.
   - `/data` is plain ext4 (`ro.crypto.state` is `unsupported`: no FBE, no metadata encryption, no dm device), 52 GB, 8.2 GB used.
   - A 30 GB `unixnu` leaves Lineage about 26 GB. The free GPT entry still has to be checked from OrangeFox (`sgdisk -p` needs root).
2. **The microSD card.** UFS stays untouched, but it needs an SDHCI driver for XNU that UniXNU doesn't have. It also moves away from the root model every port has tested, and it's slower.
3. **Wipe `userdata`,** as zeta did. That loses Lineage.

## Order of work

Each step maps to the guide's bring-up checkpoints (`/porting/bring-up`). Up to step 2, a test boot is hands-off: a one-shot boot like `once.sh`, the watchdog, then the log from pmsg. Message the other sessions before using the phone, because `once.sh` and `freeze-test.sh` share `/cache/uboot`.

0. **Repositories and a build, no phone: done 2026-10-29.** The commands are in `UniXNU-star2qlte/README.md`. UniXNU is checked out at `S9+/UniXNU`, and the SM8550, sheng and zeta repositories are in `S9+/unixnu-ref/`, all ignored by git. Results:
   - `defconfig`, `fetch` (writes `UniXNU-star2qlte/unixnu.lock`) and `status` resolve all four layers: arch from UniXNU, SoC from `UniXNU-sdm845-common` by local path, the `ipados-17.7.11-21H461` OS profile, and the device.
   - The board DTS compiles with `dtc`, and `porting-record.py check` passes (13 areas, all `planned`).
   - `build kernel` applies 59 XNU patches, builds xnu-10063.141.1 for BCM2837 (4 KiB pages) with Xcode 27's iPhoneOS SDK, and prelinks it against iPad7,1's kernelcache. The output is `UniXNU/out/star2qlte/ipados-17.7.11-21H461/star2qlte/kernel/kernel.macho` (Mach-O arm64, 52 MB). The prelink reads only the kernelcache (44 MB) from Apple's IPSW URL, with HTTP range requests, into `UniXNU/out/ipsw/21H461/`. The full IPSW isn't downloaded.
   - The log's first link error (undefined `_mockfs_*`) is expected. UniXNU's `kernel.py` runs a bootstrap pass that stops at the link, to collect compile records, before the archives exist.
   - Two fixes were needed. Homebrew now ships `lld` separately from `llvm`, so install both. UniXNU's own `zzz-boot-progress.patch` patches a hook that SM8550's `sheng-platform-power.patch` adds, so `UniXNU-sdm845-common` carries that patch unchanged (the hook is compiled out without `XNU_SHENG_PMGR`).
   - The OS profile is iPadOS 17.7.11, the only complete one in UniXNU. Its userland is plain arm64 (A10X), so nothing needs PAC stripped. Ports aiming at an iPhone UI use iOS 16.7.16 for the iPhone X (`marble`, `ios-16.7.16-20H392`, from that port's repository); iOS 26 is zeta's unfinished path.
1. **Firmware, menu, payload** (checkpoints 1–3): **done 2026-10-29, with no change to `uefi-s9plus`.**
   - `./unixnu build package` builds `UniXNU.efi` (95 KB) and the test `HelloPayload.efi` on the Mac.
   - `card.sh` here copies them, with `card/EFI/UniXNU/unixnu.toml`, to the card's ESP under `EFI/UniXNU/`, through `uefi-s9plus/card.sh put`. It pins adb to the S9+, since another phone is often on adb too.
   - rEFInd's own scan lists `UniXNU.efi`, so `refind.conf` gets no entry; a run picks it with `REFIND=UniXNU uefi-s9plus/once.sh out/Mu-star2qlte-debug.img`. UniXNU found its config on the volume it was started from, and the menu came up in portrait.
   - The side keys move and pick (`KeyMapDxe`). "Hello payload" ran: UniXNU loaded and started an EFI image from its volume, the same path DarwinBoot takes. "Restart" reset into U-Boot's marker and Lineage.
   - Not yet: UniXNU's `UNIXNU:` log. It goes only to DEBUG and to an `EFI_SERIAL_IO_PROTOCOL`, and the S9+ has neither a UART nor that protocol. For milestone 2, a small driver that provides Serial I/O into the pmsg area (or a file on the ESP) would give its log and DarwinBoot's without photos. DarwinBoot isn't built yet either: UniXNU builds it in the firmware step, and milestone 2 needs it as a driver loaded from the card (`[[driver]]` in `unixnu.toml`) or built into `uefi-s9plus`.
2. **DarwinBoot to XNU** (checkpoints 4–5): in progress, with the iPadOS 17.7.11 profile (chosen 2026-10-29). Pieces, all on the card, with `uefi-s9plus` unchanged:
   - `S9UniXNUPkg` (`build.sh`, with UniXNU's edk2 tree and toolchain) builds `S9Log.efi` and DarwinBoot.
   - rEFInd starts `S9Log.efi`. It installs an EFI Serial I/O protocol (UniXNU's only log output) and copies console text (DarwinBoot's `Print`) into DEBUG errors. RtLogDxe saves those to pmsg until ExitBootServices (uefi-s9plus `0a7ac4a`, first in `Mu-star2qlte-debug-dsdt.img`). It then starts `UniXNU.efi`. Read the log from Lineage with `adb exec-out cat /sys/fs/pstore/pmsg-ramoops-0` and `linux-s9plus/debug/pmsg-unpack.py`.
   - UniXNU loads DarwinBoot as a `[[driver]]` from `EFI/UniXNU/Drivers/`, because UniXNU normally builds it into the firmware. `card.sh` takes the kernel and ADT out of the payload image (`./unixnu build payload`; the platform seed `unique_chip_id` is in `UniXNU/unixnu.local.toml`, which git ignores).
   - Run: `REFIND=S9Log uefi-s9plus/once.sh out/Mu-star2qlte-debug-dsdt.img`. The default is `S9Log` because rEFInd matches part of a title, and both loaders' titles contain `UniXNU`. Neither DarwinBoot nor XNU on arm64 calls SetVirtualAddressMap, so RtLogDxe's watchdog resets the phone 30 s after ExitBootServices.

   Run 1 (2026-10-29 22:24, log in `out/logs/m2-run1.txt`):
   - UniXNU started, loaded its config and DarwinBoot, and booted "xnu" at its 10 s timeout. DarwinBoot validated the kernel (va `0xFFFFFFF00427C000`, pa `0xA927C000`, entry pa `0xAC3F0488`), boot args (`0xAD388000`), a 256 MiB window, the framebuffer (`0x9D400000`, 1440x2960, stride 5760, 32 bpp) and the command line `-v`, all at EL1.
   - `ID_AA64MMFR0_EL1` is `0x101122`: 40-bit physical addresses, with 4 KiB and 16 KiB granules.
   - ExitBootServices succeeded at 49.77 s. The screen then stayed at DarwinBoot's green bar until the watchdog reset the phone, and RtLogDxe logged no exception.
   - The green bar is painted before `DarwinEnter` cleans the kernel window to PoC, clears `SCTLR_EL1` M/C/I and branches to XNU. So the hang is in that sequence or in XNU before it draws.
   - The UEFI session's note that Samsung's hypervisor stops a MMU-off turned out to be unproven: no run of theirs ever executed one. U-Boot turns its MMU off on this phone before booting Linux.

   Runs 2–4 use UniXNU's entry probe (`entry_probe_reset_delay` in `board.toml`). It paints a blue bar when XNU's entry runs with the MMU off and a magenta bar just before XNU turns the MMU on, then resets the phone N s after the MMU is on. `panic_screen` doesn't fit this kernel: the probe script finds 0x9d0 bytes of padding for its 0xa1f bytes of code.
   - Run 2 (6 s delay): the bars were too quick to catch on screen. So the board now carries its own `scripts/patch-xnu-entry-probe.py`, which also writes `S9X1` and `S9X2` into pmsg (at `0xA13C07F8`/`07FC` and again 1 KiB later, because RtLogDxe's blocks with address bit 10 set don't survive a reset).
   - Run 3 (2026-10-30 06:26, `out/logs/m2-run3.*`): pmsg holds both markers. So DarwinBoot's MMU-off sequence works on this phone, and XNU's entry code runs up to the instruction that turns its MMU on. The card app `MmuOffTest.efi` (MMU off after ExitBootServices, a pmsg marker, a reset) is built but no longer needed.
   - Run 4 (06:34, 1 s delay, `timed-run.sh m2-run4`): the reset was the probe's or something as fast, not the watchdog. Lineage's kernel started 67 s after adb left. ExitBootServices came 49.96 s after the reset into UEFI, and the second reset reached Lineage's kernel in 9.52 s (ABL's `KPI: Kernel MPM timestamp`). That leaves 7.5 s, ±1 s, for the time from ExitBootServices to the reset plus Lineage's shutdown after adb left. The watchdog would make it at least 30 s.
   - Run 5 (06:41, 15 s delay, `m2-run5`): 19.6 s, 12.1 s more than run 4 for 14 s more delay, inside the ±2 s of the two runs together. So both resets were the probe's. Stage 3 waits in a loop at the instruction after the MMU enable, fetched through XNU's new mapping, so XNU turns its MMU on correctly here.
   - Run 1 had no probe, so XNU there went on past the MMU enable and then stopped for the full 30 s without drawing a character.
   - Bisecting `arm_init` (2026-10-30, logs `out/logs/m2-b*`), with the probe's stage 4: `entry_probe_reset_after = "<symbol>"` in `board.toml` (and `_in`, `_occurrence`, `_before`) moves the 15 s reset after one call. About 20 s means XNU got past the call. A watchdog reset measures about 56 s, not 35–40: the bite takes a path whose time ABL's KPI count doesn't include.

     | Boot | Reset after | Result | Past it? |
     |---|---|---|---|
     | b1 | `arm_vm_init` (call 31 of 58) | 19.8 s | yes |
     | b2 | `PE_create_console` (45) | 56.5 s | no |
     | b3 | `kernel_startup_initialize_upto` (35) | 19.8 s | yes |
     | b4 | the first `kprintf` (36) | 18.6 s | yes |
     | b5 | `PE_create_console`, panic region fixed | 19.6 s | yes |

     The bars show on screen (green, blue, magenta) and stay until the reset. The hang was `PE_create_console`'s first step, `check_for_panic_log`. Without `XNU_DT_PANIC_REGION` it maps and reads BCM2837's fixed panic-log page at physical `0x3c0fc000`, which on SDM845 isn't RAM. The OnePlus 8T port (kebab) also stopped in `PE_create_console`.
   - Fix: `CONFIG_XNU_DT_PANIC_REGION=y` in `star2qlte_defconfig`. XNU then looks for the ADT's `pram` node and, since there isn't one, skips the panic log. Rebuilding needs `./unixnu defconfig star2qlte_defconfig`, because a bare `./unixnu defconfig` keeps the old `.config`. Make doesn't track a changed `-D`, so `pe_init.o` (in `tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/pexpert/DEVELOPMENT/`) has to be back-dated with `touch -t 200001010000` first. Don't delete it: UniXNU's archive step runs `nm` on every XNU object before XNU rebuilds.
   - With the fix, the bisection went on past `arm_init` (`entry_probe_reset_in` names the function that makes the call):

     | Boot | Reset after | In | Result | Past it? |
     |---|---|---|---|---|
     | b6 | `sched_init` | `kernel_bootstrap` | 20.4 s | yes |
     | b7 | `kernel_startup_initialize_upto` #2 (just before `PE_init_iokit`) | `kernel_bootstrap_thread` | 18.7 s | yes |
     | b8 | `PE_init_iokit` | `kernel_bootstrap_thread` | 21.8 s | yes |
     | b9 | `kernel_startup_initialize_upto` #4 (after the trust cache) | `kernel_bootstrap_thread` | 19.7 s | yes |
     | b10 | `kperf_init_early` (just before `bsd_init`) | `kernel_bootstrap_thread` | 21.7 s | yes |
     | b11 | `IOKitBSDInit` | `bsd_init` | 20.8 s | yes |
     | b12 | `IOFindBSDRoot` | `bsd_init` | 57.5 s | no |
     | b13 | `inittodr` (just before `IOFindBSDRoot`) | `bsd_init` | 20.6 s | yes |

     So XNU on the S9+ runs the scheduler and its first kernel thread, starts IOKit, and enters `bsd_init`. It stops in `IOFindBSDRoot`, which waits for a root device (`IOService::waitForService` with `ROOTDEVICETIMEOUT`, then "Failed to mount root device" on iOS); the watchdog resets the phone first. With no storage driver, that's this milestone's expected end. Root is step 3.
   - XNU's console in pmsg (2026-10-30), for hands-off boots. `UniXNU-star2qlte/patches/xnu/s9-pmsg-console.patch` copies everything `console_write` and `console_write_unbuffered` get (printf, IOLog, kprintf to the console, panic text) into the pmsg area, ahead of `disableConsoleOutput`:
     - The layout is RtLogDxe's, with doubled 1 KiB blocks. XNU's log starts 64 KiB in, behind RtLogDxe's log, under an `S9XNULOG` header. Its first 16 KiB stay and the rest is a ring, up to 127 KiB.
     - `arm_init` maps the area (`ml_io_map_wcomb`, outside the RAM DarwinBoot gives XNU) right after `STARTUP_SUB_KPRINTF`. Text from before that waits in a 4 KiB buffer.
     - `xnu-log.py` splits Lineage's `pmsg-ramoops-0` into the firmware log and XNU's log. `timed-run.sh <name>` writes them to `out/logs/<name>.txt` and `<name>.xnu.txt`.
   - The first such boot (`m3-log1`, no probe, watchdog after 30 s): 7.5 KB of console, clean through VM and zone setup, the scheduler, AppleImage4, AMFI and Sandbox, the MAC framework, networking and the APFS kext. It ends in `Waiting on <dict>... IOMedia ... Apple_HFS`, the root-device wait.
   - Two findings from the log:
     - **RAM:** `vm_page_bootstrap: 47957 free pages`, about 187 MB. XNU sees only DarwinBoot's 256 MiB window (`window 0x10000000`), not the 6 GB in `dram_size`. iPadOS's userland needs far more, so the window has to grow before step 3 is of any use. The OnePlus 8T port moved to 3–4 GiB windows.
     - **Panic log:** `debug_log_init: Error!! gPanicBase is still not initialized`, since the ADT has no `pram` node. One on a reserved page that survives a reset would give XNU's panic log a home too.
   - The window. DarwinBoot sizes it from `/chosen` `darwinboot-memory-size`, which UniXNU writes from `[payload.adt] owned_memory_size` (0x10000000–0x200000000, in 2 MiB steps; 256 MiB without it). It takes the first conventional run, in map order, that fits; if none does it draws "NO WINDOW" and stops before ExitBootServices, so RtLogDxe's watchdog never arms and the phone needs a manual reboot.
     - S9Log now logs UEFI's free runs before it starts UniXNU (`m3-freeruns`): `0xA9130000-0xFDE00000` (1356 MiB) and `0x100000000-0x1FD5C0000` (4053 MiB), 5520 MiB free in all. The 256 MiB window sat at the bottom of the lower run (kernel pa `0xA927C000`).
     - `board.toml` sets `owned_memory_size = "0xE0000000"` (3.5 GiB). Only the upper run fits it, which leaves about 470 MiB of that run for what UniXNU and DarwinBoot allocate first. XNU's RAM moves above 4 GiB.
     - Boot `m3-window1` (2026-10-30): DarwinBoot placed the kernel at pa `0x10007C000` with `window 0xE0000000 bytes`. XNU reports `vm_page_bootstrap: 886687 free pages`, about 3.4 GiB (it was 187 MB), and runs to the same root-device wait. The watchdog reset it as before.
   - The panic log (2026-10-30). Panic text goes through `console_write_unbuffered`, so it reaches pmsg through the console mirror. To test it, `patches/xnu/s9-panic-test.patch` panics in `setconf`, just before `IOFindBSDRoot`, when the boot args hold `s9_panic=1`. The card's `unixnu.toml` has an `xnu-panic` entry with those args; each entry's `args` replace `board.toml`'s `kernel_args`, which is why the first try (`m3-panic1`) booted without it.
     - `m3-panic2`: pmsg had only the `panic(cpu 0 ...)` line and `MACH Reboot`. On arm64 the report itself (backtraces, versions, stackshot) is written only when there is a panic buffer: with no `gPanicBase`, `debug_log_init` leaves `debug_buf_size` at 0 and `SavePanicInfo` returns early.
     - UniXNU's ADT generator takes no `pram` node from `board.toml`, so `patches/xnu/s9-panic-region.patch` makes `check_for_panic_log` fall back to a fixed 512 KiB buffer at `0xAA000000`, in the lower free run that the window no longer uses. S9Log reserves it from UEFI (`AllocatePages` at that address, as reserved memory) and logs the result. The buffer needn't survive the reset: everything written to it also goes to pmsg.
     - `m3-panic3`: `S9LOG: panic buffer AA000000-AA080000: Success`, no `gPanicBase` errors, and the whole report in pmsg: kernel version and UUIDs, the zone map, the panicked thread's backtrace (12 frames) and "Stackshot Succeeded", then `MACH Reboot`. The watchdog reset the phone about 25 s later.
3. **Storage and root** (checkpoints 6–7): in progress (2026-10-30). `launchd` runs from the restore ramdisk, mounted by Apple's APFS (`m3-rd3`). XNU reads LUN 0 and its GPT through its own request list (`m3-ufs3`, `m3-sched8`, read only). XNU's timer works (`m3-sched8`: ArmCpu needed SDM845's INTID 19, and `cpus=1`). A read-only block driver publishes LUN 0 and its partitions as IOMedia, `disk0` to `disk0s29` (`m3-ufsblock1`), and reads them back intact (`m3-ufshash1`). The OS and SystemOS images are on UFS as `unixnu` (#30) and `unixnu-sysos` (#31), carved and written on 2026-10-31. **2026-11-11: the OS image is the root** (`m3-root1`..`m3-root8`): SystemOS mounts, dyld maps the shared cache, and the OS's own launchd runs its boot tasks up to `mount-phase-1`; the details and what's next are in `HANDOFF.md`, "The OS image as root". **With a writable Data volume in RAM** (`m3-data1`..`m3-data3`), launchd passes both mount phases and starts about 200 processes. SpringBoard, mediaserverd and liveactivitiesd then crash in a loop with signal 5; SpringBoard's reason is `failed to find the main CADisplay` (`m3-sb1`). See `HANDOFF.md`, "The Data volume" and "Why SpringBoard traps". **Later on 2026-11-11, the lock screen** (`m3-aks3`): with the GOP display, a 1 GiB Data RAM disk, an owned AppleKeyStore (liveactivitiesd force-unwrapped `MKBEventsRegister`, which needs one) and `sleep-disabled`, SpringBoard draws the lock screen's clock and date about 8 minutes after power-on. About 25 s later iOS turns that display off. Faster UFS polling and a cacheable copy (`s9ufsspin`, `s9ufscache`) brought the lock screen in from about 13 minutes. With all eight cores (`smp=1`, card entry `xnu-smp`, `m3-smp2`) the lock screen comes about twice as soon. See `HANDOFF.md`, "The lock screen" and "Speed".

   A small root first: the IPSW's restore ramdisk, as XNU's memory disk.
   - The OS image is 4.9 GB (and SystemOS 3.1 GB), too big for RAM. The restore ramdisk of the Erase identity (`044-75545-038.dmg`, 176 MiB) is a plain, uncompressed APFS container (`NXSB` at byte 32) with Apple's `launchd`, `restored_external` and a small `/System`.
   - `UniXNU-star2qlte/scripts/make-ramdisk-root.py` fetches it and its `RestoreTrustCache` by HTTP range requests (checked against the BuildManifest digests) into `UniXNU/out/ipsw/21H461/restore/`. It writes `ramdisk.img` (the container out of its IM4P) and `ramdisk.trustcache`, a one-module bundle. Apple ships that trust cache as version 1 (22-byte entries), and DarwinBoot takes only version 2, so the script widens each entry with a launch-constraint category of 0.
   - Payload: `./unixnu build payload --data-ramdisk out/ipsw/21H461/restore/ramdisk.img --owner-trust-cache out/ipsw/21H461/restore/ramdisk.trustcache`. `--owner-trust-cache` skips the profile's trust-cache pins.
     - The ADT then has `RAMDisk` and `TrustCache` slots, and DarwinBoot refuses an entry that lacks either file. So every `xnu` entry in the card's `unixnu.toml` now has `initrd = "Payloads/scratch-data.img"`, and `card.sh` copies the trust cache and the ramdisk when the payload has them.
     - `size_mib` is 448.
     - XNU's `IOFindBSDRoot` turns `/chosen/memory-map/RAMDisk` into `md0` by itself, and the `xnu-rd` entry roots on it with `rd=md0`, without any storage driver.
   - `m3-rd1` (2026-10-30): `Added memory device md0/rmd0 ... for 000000000B000000`, `BSD root: md0`, then `load_init_program: attempting to load /sbin/launchd`, `failed loading /sbin/launchd: errno 8` and `panic: Process 1 exec of /sbin/launchd failed`. Exec found no image activator for `launchd` (ENOEXEC). (Not APFS's doing, as `m3-rd2` showed.)
     - 508 of the ramdisk's 839 files, `launchd` among them, are decmpfs type 4 (zlib in the resource fork). In all they hold 971 MiB uncompressed, so decompressing them on the Mac would outgrow DarwinBoot's 256 MiB ramdisk limit.
     - The kernel has `FS_COMPRESSION`, and `com.apple.AppleFSCompressionTypeZlib` loaded before root. decmpfs logs whenever a file has an unregistered type, and it logged nothing. So XNU most likely read `launchd`'s empty data fork as a plain file, with decmpfs never consulted, and got zeros. `patches/xnu/s9-exec-debug.patch` (diagnostic) logs each decompressor registration and, on ENOEXEC, the bytes read, `UF_COMPRESSED` and `MNT_LOCAL`.
   - `m3-rd2` (2026-10-30, with that patch): decmpfs was never the problem. All eleven decompressor types register, zlib (4) among them. The ENOEXEC line says `size 184549376 fs mockfs`: `launchd` was the whole 176 MiB device, read through **mockfs**, not APFS.
     - mockfs (`MOCKFS`, which UniXNU's arch profile builds in for its test images) is the last *static* `vfsconf` entry. A kext's `vfs_fsadd` takes a slot after it, so `vfs_mountroot` tries mockfs before APFS. mockfs's `mountroot` takes any device and serves it as its one file, under any name.
     - Fix: `patches/xnu/s9-mockfs-apfs-root.patch`. mockfs declines (EINVAL, which `vfs_mountroot` passes over quietly) a root device with `NXSB` at byte 32, and logs `s9mockfs: root device is an APFS container`. `vfs_mountroot` then reaches APFS. UniXNU's own `N4KROOT` test images still mount as before.
   - **`m3-rd3` (2026-10-30): APFS mounts the ramdisk, and launchd runs.**
     - Mount: `s9mockfs: root device is an APFS container`, then `apfs_vfsop_mountroot`, `container_rootmount: boot from ramdisk /dev/md0` and `mount-complete volume ramdisk` (md0s1, 4 KiB blocks, unencrypted). APFS logs that it found no root snapshot (`Need authenticator`, no `root-snapshot-name` in the DT) and mounts the live volume read-only.
     - launchd: `load_init_program: attempting to load /sbin/launchd` succeeds, so AMFI takes the trust cache, and decmpfs serves the compressed binary. `hello from launchd.1`; launchd (Darwin Bootstrapper 7.0.0) reads `boot-args = -v rd=md0 s9ufs=1` and starts the restore environment. Its boot tasks run, and the read-only root refuses `/private/var/mobile/tmp`, as it would on an iPad.
     - It spawns `xpcproxy` (pid 3) and then `restored_external`. AMFI reports a launch-constraint violation in non-enforcing mode, and `restored_external` starts. It then looks up `com.apple.logd` and `com.apple.system.logger`, which the restore ramdisk doesn't run, and waits: it serves a restore host over USB, and the S9+ has no USB device driver in XNU. The watchdog reset the phone 30 s after ExitBootServices.
     - So XNU's user space runs on the S9+: dyld, libobjc, launchd, XPC and AMFI with Apple's binaries, from a root mounted by Apple's APFS. The next root is the real OS image on UFS.

   UFS: what UEFI leaves. S9Log now also logs (only reads) GCC's UFS branches, the host and the apps SMMU before it starts UniXNU (`m3-rd1`):
   - GDSC on (`0xF8222000`). AXI, AHB, UniPro, ICE, PHY aux, the aggregate AXI and the three symbol clocks are all on. Offsets are from mainline's `gcc-sdm845.c`: AXI `0x7700c`, AHB `0x77010`, UniPro `0x77054`, ICE `0x77058`, aux `0x7708c`, aggregate `0x82024`. SM8550's GCC offsets in ShengUfs don't apply.
   - Host: `CAP 0x1587031F` (32 slots, auto-Hibern8, 64-bit addressing, crypto) and `VER 0x210` (UFSHCI 2.1). `HCE 1`; `HCS 0x10F` (link up, both lists and UIC ready, power OK). Request lists at `0xA7B7D000` and `0xA7B7E000` in UEFI's memory, running, doorbells 0, `IS 0x400` (only UIC command completion).
   - Apps SMMU: `sCR0 0x290406` (on, unmatched streams fault), 77 stream groups (8 valid), 46 context banks, 4 KiB pages, 48-bit addresses. UEFI maps the UFS stream (`SMR 0x800F0100`: 0x100, mask 0xf) to context bank 2 with `CBAR 0x10000`, `CBA2R 1` (VA64) and `SCTLR 0xE0` (translation off). That's Linux's qcom bypass-quirk layout: DMA addresses are physical, up to 48 bits.
   - So XNU needs no clock, PHY or SMMU write to use UFS. It only has to stop UEFI's request list, point it at its own memory and start it again. That's ShengUfs's production `hostBringUp`.
   - Its SMMU step would refuse this mapping, though. ShengUfs's planner calls an existing mapping of its stream with a mask "conflicting", and it hard-codes stream `0x60` with mask 0. The SDM845 version should reuse a bypass mapping it finds and write nothing.

   ShengUfs against the S9+ (`unixnu-ref/ShengUfs`, at the revision UniXNU pins):
   - Constants to change: the UFS stream (`0x100`/`0xf`), the host's map size (`0x1000`, so it stays clear of the PHY at `0x1d87000`), the SMMU size (`0x80000`) and the compatible string.
   - Its transport is portable as it is: one polled slot, 4 KiB LBAs, READ(10), wake with START STOP UNIT, TEST UNIT READY.
   - The root path is sheng's. It looks for a GPT entry named `userdata` holding a `SHNGROOT` manifest with `OS` and `SystemOS` windows, and publishes those windows only after VerifiedRoot authenticates the volume UUID. That pulls in `VirtioMmioBlock`'s IOStorageFamily bindings and the owner-root/verified-root build chain (`sheng_defconfig`).
   - `UniXNU-star2qlte/package/Sdm845UfsProbe.cpp` is a first, read-only step that needs none of that. It's built by `scripts/build-sdm845-ufs-probe.py` (the compile-record method of UniXNU's `build-arm-driver.py`) from `board.toml` `[kernel] archives`. That list replaces the arch profile's, so it repeats it. The archive is force-loaded through `CONFIG_XNU_EXTRA_LD_ARCHIVES`, and `patches/xnu/s9-ufs-probe-personality.patch` starts it on the root device.
   - With `s9ufs=1` (the `xnu-rd` entry), the probe:
     - checks the bypass mapping;
     - takes over the request list in a contiguous buffer;
     - sends NOP OUT, queries `bCurrentPowerMode` and wakes the device if needed;
     - sends TEST UNIT READY and READ CAPACITY;
     - reads LUN 0's GPT and logs each partition.
     It writes nothing to the medium, the SMMU or the clocks.
   - `m3-rd2`: the probe found the host as S9Log did, after ExitBootServices (`hcs 10f`, doorbell 0, `rsr 1`, `smr5 800f0100 s2cr 2 cb2 cbar 10000 cba2r 1 sctlr e0`), so the bypass check passed. It got a contiguous buffer at `0x1_1272F000`, moved the request list there and restarted it (`request list at 1:1272f000`), and then logged nothing more. Every path in its submit loop logs, and the loop has a 200 ms deadline. The panic came over 60 s later, so the NOP OUT never returned: most likely a register read stalled once the host fetched a descriptor above 4 GiB.
     - `m3-rd3` tried a buffer below 4 GiB (`inTaskWithPhysicalMask`, mask `0xFFFFF000`), as UEFI's list was, and got `no DMA buffer`. XNU's window (`owned_memory_size`, 3.5 GiB) lies all in UEFI's upper free run from `0x1_0000_0000`, so XNU owns no memory below 4 GiB.
     - `m3-ufs1` (2026-10-30): S9Log reserves 1 MiB at `0xAA100000` (`UFS_DMA`, after the panic buffer in the lower free run) as `EfiReservedMemoryType` (`S9LOG: ufs dma AA100000-AA200000: Success`). The probe maps it Normal non-cacheable (`IODeviceMemory`, `kIOMapWriteCombineCache`) and puts its request slot there.
       - Result: `request list at 0:aa100000`, `NOP OUT: ring (utrd aa100000)`, `NOP OUT: first poll db 1 is 0`, then nothing, with launchd running on the other CPUs. So the address wasn't the cause. Once the doorbell is set, the probe's thread stops inside its 200 ms loop.
       - The likeliest cause is a register read that never returns once the host starts the request. One explanation would fit that: UEFI's UFS driver stops its clocks (AXI, UniPro) or parks the link at ExitBootServices, after S9Log's reads, which showed AXI, UniPro and ICE as `0x4221` (on, hardware-gated) and the rest on.
     - `m3-ufs2` (2026-10-30): the probe reads GCC's UFS branches itself after ExitBootServices and logs about every 20 ms while it polls.
       - GCC: `gdsc f8222000 axi 4221 ahb 1 unipro 4221 ice 4221 aux 1 aggre 1 txs0 1 rxs0 1 rxs1 1`, the same as S9Log saw before ExitBootServices. So UEFI doesn't stop the clocks.
       - Poll: `NOP OUT: poll 1 db 1 is 0`, and no second line, which was due ~20 ms later. The probe's thread stops a moment after the doorbell, while launchd runs on the other CPUs.
     - **The blocker, as far as it's found:** once the host takes a request from XNU, the probe's CPU stops running the probe. The request list is idle and valid, the clocks are on and the SMMU maps the stream in bypass, so it isn't any of those. Two explanations fit:
       1. An interrupt that XNU doesn't handle, firing on that CPU without end. The apps SMMU has `sCR0` fault interrupts enabled (`GFIE`, and unmatched streams fault), so a faulting UFS transaction would raise one. The UFS host's own interrupt is off (`IE 0`).
       2. A register read that never returns, held in the interconnect.
     - **`m3-ufs3` (2026-10-30): XNU reads the S9+'s UFS.** The probe turns interrupts off on its CPU (`ml_set_interrupts_enabled`) from the doorbell to the end of each command. It logs the SMMU's fault registers and the GIC distributor's pending SPIs before, on the first poll and at the end. IOLog still reaches pmsg with interrupts off; only its os_log copy is dropped.
       - Every command completes, each on the first poll. The NOP comes back (`NOP IN: type 20 tag 1 response 0`), and `bCurrentPowerMode` reads `11` (active, so no START STOP UNIT). TEST UNIT READY is good, and READ CAPACITY gives `last LBA 15604735, 4096-byte blocks`. Two READ(10)s fetch the GPT (`usable 6-15604702, 36 entries`) and its 29 partitions, matching adb's (`part 29 userdata: 1776136-15604702`), then `done, LUN 0 read through XNU's own request list`.
       - The SMMU logs no fault (`sgfsr 0`; context bank 2's `FSR 0x400` is just its format field). The SPIs pending at the GIC (95, 386, 546 and others) are all disabled at the distributor, the same before and after the doorbell. So no device interrupt took the CPU.
       - So the stops in `m3-ufs1/2` weren't UFS. The busy loop (200 ms of `IODelay`) was preempted, by XNU's timer or an IPI, and the thread never ran again, while launchd ran on the other CPUs. It looks like a scheduling problem in this port: a preempted kernel thread left on a CPU's run queue and not woken there (a missing IPI or wake from WFI is one guess). It needs its own test (a thread that spins past its quantum and logs `cpu_number()` before and after). It matters beyond UFS, for any driver that waits.
     - The scheduler test (`s9sched=1`, card entry `xnu-sched`, in `Sdm845UfsProbe.cpp`), `m3-sched1` (2026-10-30). The matching thread starts three kernel threads, a 500 ms spinner, a sleeper (`IOSleep (10)` ×50) and a watcher (`IOSleep (100)`), then spins 500 ms itself. Every thread logs with IOLog.
       - `8 CPUs (max cpu number 7), matching thread on cpu 0`, then `kthread: start on cpu 0, interrupts 1, preemption level 0` and `sleeper: start on cpu 0`. Then none of the four threads logged again: the spinner never reached 50 ms, no sleep returned, and the matching thread never came back from its first `IOSleep (20)`. launchd ran as usual.
       - Only CPU 0 runs. `ArmCpu` starts the secondaries only with `sheng-smp=1` (UniXNU's `drivers/ArmCpu/ArmCpu.cpp`, `probe`), and 8 is the topology's count. So the threads weren't stranded on another CPU: launchd and they share CPU 0.
       - Every stop so far came at an IOLog made with interrupts on. With interrupts off (`m3-ufs3`), IOLog skips its `os_log` half (`oslog_is_safe`) and prints only to the console, and nothing stopped. So the suspect is IOLog's `os_log` blocking kernel callers at this stage of boot. launchd's lines take another path.
     - `m3-sched2` (2026-10-30): the same threads, each line printed with interrupts off (console only) and stamped with the ms since the test began. Same result, so it isn't `os_log`: `0 ms: match: start`, `44 ms: kthread: start`, `44 ms: sleeper: start`, then nothing from any of them.
     - **The cause: no timer, ever.** Two things in UniXNU's `ArmCpu` combine:
       1. `IODelay` doesn't spin. ArmCpu never sets `cpu_idle_latency`, so `ml_delay_should_spin` is always false. With interrupts on, every `IODelay` sleeps on a timer (`assert_wait_deadline`, XNU's `_clock_delay_until_deadline_with_leeway`). The "spinners" were waiting for timed wakeups like the sleepers. With interrupts off (`m3-ufs3`), `IODelay` spins in `machine_delay_until`, which is why that run worked.
       2. The timer is never turned on. `ArmCpu::start` creates its `IOCPUInterruptController` for `ml_get_max_cpu_number () + 1` CPUs (8, from the topology), enables it for the boot CPU only, then calls `registerInterrupt`. XNU's `registerInterrupt` waits (`assert_wait (this)`) until every CPU has enabled the controller. Without `sheng-smp=1` the other 7 never do, so ArmCpu's start thread waits forever before `initCPU (true)`, the step that enables the boot CPU's virtual timer (`CNTV_CTL_EL0`). The log line `IOCPUInterruptController: not registry member at registerService()` comes just before that wait; it follows each stop in every run.
     - Boot reaches launchd without a timer at all, because nothing on that path waits for a time. Anything that does (an `IOSleep`, a timeout, an `IODelay` with interrupts on) waits forever.
     - Fix, on the card only: every `xnu` entry in `card/EFI/UniXNU/unixnu.toml` gets `cpus=1`. XNU's `ml_parse_cpu_topology` then keeps only the boot CPU, `max_cpu_id` is 0, and ArmCpu's controller is complete with one CPU. The upstream fix belongs in ArmCpu: size the controller for the CPUs it starts (1 without `sheng-smp`), and set `cpu_idle_latency` so short delays spin.
     - `m3-sched3` (2026-10-30), `xnu-sched` with `cpus=1`: `1 CPUs in the topology`, so the trim works, but the threads stop at 43 ms just as before. So the controller's wait isn't the only thing in the way: either `ArmCpu::start` still doesn't reach `initCPU`, or the timer is on and its interrupt (PPI 27) never arrives. `cpus=1` stays on the entries; it's needed either way.
     - `m3-sched4` (2026-10-30): `patches/xnu/s9-timer-state.patch` prints ArmCpu's counters and the CPU's own timer registers as launchd starts, a point that needs no timer:
       - `armcpu registered 1 gic_ready 1 timer irqs 0 ipis 0`. ArmCpu got through `initCPU`, and the GIC is set up (`isenabler0 80000ff`: SGIs 0–7 and PPI 27; `pmr f0`, `igrpen1 1`), yet it has taken no timer interrupt.
       - `cntv_ctl 5` (enabled, condition met, not masked), `cval 44941ab9`, `cntvct 0`, `daif 200` (IRQs unmasked).
     - `m3-sched5` (2026-10-30): the same snapshot early (at the scheduler test, before ArmCpu) and late (launchd). The raw `CNTVCT` reads in it are garbage (one is the spin loop's counter), so `m3-sched4`'s `cntvct 0` was a bad reading too. `mach_absolute_time` is good, and it advances 1.27 s between the two.
       - Early: `cntv_ctl 1` (enabled), deadline 4 ms ahead (`tval 1508d`); ArmCpu not yet registered.
       - Late: `cntv_ctl 5`, `tval ffe97935`. The deadline passed 77 ms earlier and the timer is asserting its output, unmasked. Yet `timer irqs 0`, with IRQs unmasked on the CPU (`daif 200`).
       - So the virtual timer fires, and its interrupt (PPI 27) never reaches the CPU. ArmCpu writes `0xffffffff` to the redistributor's `IGROUPR0`, putting every SGI and PPI into non-secure group 1, the only group it enables and acknowledges (`ICC_IGRPEN1_EL1`, `ICC_IAR1_EL1`). That reads back 0 (`igroupr0 0`, `igrpmodr0 0`: group 0). Its `ISENABLER0` write stuck, except SGIs 8–15 (`80000ff`), which looks like secure firmware keeping those.
     - `m3-sched6` (2026-10-30): `s9_gic_state` in the probe reads the boot CPU's redistributor (frame +0, `GICR_TYPER` affinity 0, MPIDR `81000000`) and CPU interface, early and late.
       - Late: `isenabler0 80000ff`, `ispendr0 10080000`, `isr_el1 0`, `hppir1 3ff` (nothing pending for the CPU), `rpr ff`. PPI 27 isn't pending. **INTID 19 is.**
       - SDM845 wires the generic timers to PPIs 1, 2, 3 and 0 (mainline `sdm845.dtsi`, the `arm,armv8-timer` node): secure physical 17, non-secure physical 18, **virtual 19**, hypervisor 16. ArmCpu assumes the SBSA's numbering, where the virtual timer is INTID 27, and enables and dispatches only 27. So XNU's deadlines fired, sat pending on INTID 19 (disabled), and never reached the CPU.
       - The `IGROUPR0` reads mean nothing: with security on (`GICD_CTLR.DS` 0) the group registers are secure-only, and read as 0 from the non-secure side. Setting bit 27 also read back 0.
     - Fix: `UniXNU-star2qlte/scripts/patch-armcpu-sdm845.py`, run from `board.toml` `[kernel] archives` around `component:ArmCpu`. It enables INTID 19 in the redistributor (`kSgiPpiEnable`) and passes INTID 19 to `rtclock_intr` like 27.
       - The tree's `drivers/ArmCpu` is a symlink to UniXNU's checkout, which must not change, and UniXNU's tree assembly expects that symlink at every step. So the script swaps it for a patched copy before ArmCpu compiles, and `--restore` puts the symlink back after. The compiled `libArmCpu.a` has `mov w9, #0x808ffff` and `cmp x8, #0x13`.
       - The upstream fix: take the virtual timer's INTID from the device tree's `arm,armv8-timer` node (its third entry). Also size the `IOCPUInterruptController` for the CPUs ArmCpu starts, and set `cpu_idle_latency`.
     - **`m3-sched7` (2026-10-30): the timer works.** The matching thread came back from its timed waits (`76 ms: match: cpu 0, 2 spins`), the first timed wakeup on the S9+. Then XNU panicked on its own check, `IOLog called with interrupts disabled`: once the CPU is up (`gCPUsRunning`), IOLog with interrupts off is forbidden, and the test's console-only print and the probe's poll loop both did that. Both now log with interrupts on. The probe no longer turns interrupts off, since its stops were the missing timer.
     - **`m3-sched8` (2026-10-30): timed waits work.** The two spinners run their full 300 ms (`kthread: done, 12174 spins`). The sleeper wakes all 30 times (`wakeup 30` at 397 ms), and the watcher logs its 20 rounds 100 ms apart, the plain IOLog included. The UFS probe, now polling with interrupts on, reads LUN 0 and its GPT (`done, LUN 0 read through XNU's own request list`). launchd runs the restore environment as before, up to `restored_external` and `mount_tmpfs`.
     - The block driver, `Sdm845UfsBlock` (in `Sdm845UfsProbe.cpp`; `s9ufsblock=1`, card entry `xnu-ufsblock`, without `s9ufs=1`). It's an `IOBlockStorageDevice` for LUN 0: 4096-byte blocks, read through the probe's transport (READ(10), up to 128 KiB a command, into the reserved DMA memory and copied out). It's read only: it reports itself write-protected and refuses writes. iOS's IOStorageFamily does the rest. Its `IOBlockStorageDriver` publishes the disk, and `IOGUIDPartitionScheme` the partitions.
       - The base class lives in the IOStorageFamily kext, which XNU isn't linked with. `scripts/audit-sdm845-storage.py` (UniXNU's `audit-storage-interface.py`, against this board's prelinked kernel) finds the class's vtable, metaclass, base constructor and destructor there, and its 190 slots (176 kernel bindings).
       - `scripts/build-sdm845-ufs-block-bindings.py` (UniXNU's `build-virtio-mmio-bindings.py`, for this class) checks that the class fills all 190 slots and adds none. It binds the 15 IOBlockStorageDevice imports to their kext addresses, from the audit's record (`package/sdm845-storage-audit.json`), and archives them with the probe.
       - The kext's addresses don't move when XNU changes. Rerun the audit after a build and compare. With the driver in, the kernel exports those bindings itself, so the audit now leaves out exports into IOStorageFamily. Against this kernel only 14 kernel-linked slots moved, and none of the bound ones.
       - The personality (`s9-ufs-probe-personality.patch`) matches `IOResources` once IOBSD is up, like UniXNU's NativeRamBlock. Before anything else, `start` checks that the bound metaclass is the one IOKit knows as `IOBlockStorageDevice`, 0x90 bytes, derived from IOService (0x88). That stands in for UniXNU's live QEMU check.
     - **`m3-ufsblock1` (2026-10-30): iOS sees the S9+'s UFS.**
       - The ABI check matches (`metaclass 0xfffffff006add1d0 (bound 0xfffffff006add1d0), 144 bytes ... match`). The driver adopts the host as the probe did and registers with `LUN 0, 15604736 blocks of 4096 bytes, read only`.
       - 5 s later it lists 29 IOMedia: `disk0` (`Samsung S9+ UFS LUN 0 Media`, 63916998656 bytes, `GUID_partition_scheme`), then `disk0s1` `modemst1` through `disk0s29` `userdata` (56641810432 bytes, type `1B81E7E6-...`). All are read only.
       - Partition 3, `fsc`, isn't published. It's one block long (start and end both 1288). IOGUIDPartitionScheme seems to treat start = end as invalid; it doesn't matter here.
       - No read failed, and launchd ran the restore environment as before, up to `restored_external`.
       - `unixnu` and `unixnu-sysos` should now appear as `disk0s30` and `disk0s31`, each holding a read-only APFS image (not yet booted with them).
     - **`m3-ufshash1` (2026-10-31): the driver's reads are byte-exact.** With `s9ufshash=1` (card entry `xnu-ufsblock`) the driver hashes `/dev/rdisk0s19`, `s20` and `s21` (`dtbo`, `boot`, `recovery`) in the kernel, through `vnode_open` and 1 MiB `vn_rdwr` reads, after listing the media. All three SHA-256s match Lineage's `sha256sum` of `sda19`–`sda21` from the same boot cycle (`out/logs/m3-ufshash1.lineage.txt`): 8 MiB in 471 ms, 64 MiB in 3760 ms and 69 MiB in 4035 ms, about 17 MiB/s through the raw device.
     - For the UFS driver, then: ShengUfs's transport works on SDM845 as it is, through UEFI's bypass mapping and a request list below 4 GiB that S9Log reserves. It needs no clock, PHY or SMMU write. Since `m3-sched7` each command's short poll runs with interrupts on (each finishes on its first poll).
     - The pmsg logs from this run have a few flipped bits (`s1ufs`, `NO@ OUT`): RtLogDxe's memory across the reset, not XNU.

   The `unixnu` partitions: the plan, approved by the owner on 2026-10-30 and revised on 2026-10-31 (two partitions, typed APFS). **Done on 2026-10-31** (at the owner's request, in the iOS S9+ Port session):
   - The GPT now has #29 `userdata` 1776136–8264447 (same type, GUID and name, attributes 0), #30 `unixnu` 8264448–9748223 and #31 `unixnu-sysos` 9748224–10554623, both typed APFS. `sgdisk --verify` found no problems.
   - `e2fsck` was clean before and after `resize2fs` to 6487808 blocks; the second `e2fsck -y` fixed only resize2fs's quota counts, and a recheck was clean. Lineage boots with `/data` at 24G (8.3G used).
   - Both images were `dd`'d to `sda30` and `sda31`, and their read-backs from flash match `d8808bea…edc9c` and `b4908cde…0414f`. The staged copies are deleted.
   - Backups on the Mac, in `out/carve-backup/` (git-ignored): `sda29.img.gz` (raw `userdata` before the shrink, 8.8 GB, `gzip -t` ok), the GPT before (`sda-gpt.bin`, `sda-gpt-before.txt`) and after (`sda-gpt-after.bin`, `-after.txt`), and LUN 0's first and last 24 KiB.

   The plan as it was run. Read over adb on 2026-10-30, read-only:
   - LUN 0 has 15604736 sectors of 4096 bytes, and its GPT holds up to 36 entries, 29 of them used.
   - `userdata` is #29, sectors 1776136–15604702 (13828567 sectors, 52.8 GiB).
     - Its type GUID is `1B81E7E6-F50D-419B-A739-2AEEF8DA3335`; Samsung reuses that as its unique GUID too.
     - Attributes 0. Lineage's ext4 on it has 13828096 blocks (471 spare at the end), 8.4 GiB used.
   - The carve, from OrangeFox with `/data` unmounted:
     1. Back up first: OrangeFox's Data backup to the microSD card, or `adb pull` of `/sdcard`.
     2. `e2fsck -f -y /dev/block/sda29`, then `resize2fs /dev/block/sda29 6487808` (24.75 GiB, leaving 504 blocks spare at the end of the new partition, about the 471 it has now).
     3. `sgdisk --delete=29 --new=29:1776136:8264447 --typecode=29:1B81E7E6-F50D-419B-A739-2AEEF8DA3335 --partition-guid=29:1B81E7E6-F50D-419B-A739-2AEEF8DA3335 --change-name=29:userdata /dev/block/sda`. That's 6488312 sectors, 24.75 GiB, with the same start, type, GUID and name.
     4. `sgdisk --new=30:8264448:9748223 --typecode=30:7C3457EF-0000-11AA-AA11-00306543ECAC --change-name=30:unixnu /dev/block/sda`, then `sgdisk --new=31:9748224:10554623 --typecode=31:7C3457EF-0000-11AA-AA11-00306543ECAC --change-name=31:unixnu-sysos /dev/block/sda`. #30 is 1483776 sectors (6077546496 bytes, the OS image exactly), starting 1 MiB-aligned; #31 is 806400 sectors (3303014400 bytes, the SystemOS image exactly). `sgdisk -i 30` and `-i 31` should show type "Apple APFS". The 5049279 sectors after #31 (19.3 GiB) stay free for a Data partition.
     5. Then `sgdisk --verify`, `e2fsck -f /dev/block/sda29`, and reboot to Lineage to check `df /data`.
     6. Write the images (OrangeFox, or Lineage after `adb -s $ANDROID_SERIAL root`; both shells are root):
        - On the Mac: `adb -s $ANDROID_SERIAL push out/root-image/unixnu-os.img /sdcard/`, and the same for `unixnu-systemos.img` (9 GB; `/data` has about 16 GB free after the shrink).
        - Check the partitions: `grep PARTNAME /sys/class/block/sda3[01]/uevent` shows `unixnu` and `unixnu-sysos`; `/sys/class/block/sda30/start` and `size` read `66115584 11870208`, `sda31`'s `77985792 6451200` (512-byte units).
        - Check the copies: `sha256sum /sdcard/unixnu-*.img` gives `d8808bea18b949142b3e47bbcb780c3f22faaacd9b40a88f77c23557181edc9c` (os) and `b4908cde41d23e6bc05e6af51a2c9eeb00cf0f863a6a18b1600c96a3fd70414f` (systemos).
        - `dd if=/sdcard/unixnu-os.img of=/dev/block/sda30 bs=1048576 conv=fsync` and `dd if=/sdcard/unixnu-systemos.img of=/dev/block/sda31 bs=1048576 conv=fsync`, then `sync; echo 3 > /proc/sys/vm/drop_caches`.
        - Read back: `dd if=/dev/block/sda30 bs=1048576 count=5796 | sha256sum` and `dd if=/dev/block/sda31 bs=1048576 count=3150 | sha256sum` give the same two hashes. Then delete the copies from `/sdcard`.
        - Never `dd` to `/dev/block/sda` itself.
   - Why the 2026-10-31 revision: iOS's `AppleAPFSContainerScheme` matches on the partition's content hint, so a `8300`-typed partition would never be probed. The images are raw APFS containers, one per partition, not windows in UniXNU's `SHNGROOT` layout. `scripts/make-unixnu-root-image.py` builds both from the IPSW into `out/root-image/` (two runs, same hashes; both attach on the Mac). iOS 17 keeps most of its libraries in SystemOS, so it gets its own partition.
   - Lineage keeps about 24.7 GiB (8.4 used). The images go on with `dd` from Lineage or OrangeFox (there's no fastboot). They'll be `disk0s30` and `disk0s31` to iOS.
   - Risks:
     - An Odin flash with a PIT (or "re-partition") puts the stock layout back and wipes `unixnu`.
     - A shrink that goes wrong loses `/data`, hence the backup.
4. **Input.** Touch (GENI I2C and S6SY761) and buttons. In progress (2026-10-31): the touch chip answers from XNU.
   - `Sdm845TouchProbe` (`package/Sdm845TouchProbe.cpp`, in `libSdm845UfsProbe.a` with the UFS driver, matched on `IOResources` like it). `s9touch=1` only reads the pins, interrupts, SMMU and clocks; `2` also reads the S2DOS05 and the chip; `3` turns the touch supplies and the engine's clocks on, then puts both back. Card entries `xnu-touch` and `xnu-touch3`.
   - `m4-touch1` (2026-10-31, level 1): clean, launchd up to `restored_external`. Pins 31/32 are plain GPIOs (function 0), interrupt pin 120 is low, and the SE3 engine's clocks are off as UEFI leaves them.
   - **`m4-touch3` (2026-10-31, level 3): the S6SY761 answers.**
     - The S2DOS05's EN register reads `19` at handoff (LDO2 1.8 V and LDO3 3.0 V off). The probe sets it to `1f`, waits 150 ms, and afterwards puts back `19` (`ok (reads 19)`).
     - Through the GENI engine (FIFO mode, 400 kHz) the first write to 0x48 times out. The pins are still in GPIO mode, not the QUP function, so the engine never reaches the bus. Bit-banged on pins 31/32 every read works.
     - First event `boot complete`, BOOT_STATUS `20` (application), device id `3761`, PANEL_INFO `10 00 10 00 05 a0 0b 90 10 21 03` (4096 × 4096 logical, 16 tx channels), FIRMWARE_INTEGRITY `80` (ok). Pin 120 goes high once the event is read.
     - No panic, and launchd ran as before.
   - The probe runs three times a boot, since `start` returns false and IOKit rematches it each time `IOResources` changes. Each run restores what it changed, but a driver needs a one-shot guard.
   - Next: the touch pins in their QUP function for the GENI engine (or a bit-banged bus to start with), the interrupt on pin 120, and an `IOHIDDevice` for UniXNU's ShengHidInput.
5. **GPU.** The a6xx backend. Whether SpringBoard draws anything before this is unknown: zeta reached Home with only partial graphics, and the guide documents no software path.
6. **Later.** Brightness, power policy, then Wi-Fi and audio if ever.

## Open questions

- What does `ArmSmmu4K` write, and does SDM845's hypervisor allow it? (Steps 3 and 5.)
- 6 GB of RAM against the iPhone 17 Pro Max's 12 GB: is the IPSW's memory policy (jetsam) too tight? zeta's Duo 2 has 8 GB.
