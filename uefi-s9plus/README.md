# UEFI for the S9+ (first boots)

Mu-Silicium UEFI for the S9+, loaded by U-Boot, with a GOP framebuffer and UFS block I/O. It's for mainline Linux, Windows on ARM and later UniXNU (XNU), not Android. It builds (`out/Mu-star2qlte.img`, 1.0 MB, FD 30% full) and boots from U-Boot to its boot manager (see "First boots").

## Where it sits

```
ABL ─→ U-Boot (BOOT) ─┬─ lineage, lineage24 …   Android, as now
                      ├─ uefi                   /cache/uboot/os/uefi/boot.img (planned)
                      ├─ once.sh                /cache/uboot/test, one boot, then Lineage again
                      └─ Fastboot ─→ test.sh    RAM boot, nothing written
```

U-Boot stays in BOOT. Android can't boot through UEFI the way it boots through U-Boot. UEFI loads Android boot images generically, but it doesn't pick the DTB by `msm-id`/`board-id`/revision (`abldtb select`) or pass on ABL's kernel arguments (panel ID, `androidboot.*`, Samsung's `sec_*`), which Samsung's drivers and Android init need. Recovery (ABL's key combo into RECOVERY) and Download Mode don't involve U-Boot or UEFI either way.

Keymaster: if ABL ever loaded this image directly, its header would have to carry the ROM's OS version and patch level, as U-Boot's does (see "Booting Android from U-Boot" in the main README). `star2qlte.toml` already sets 17.0.0 / 2026-10. Loaded from U-Boot, it doesn't matter: ABL reports U-Boot's header.

## Files

- `star2qltePkg/`: device package, copied from Mu-Silicium's `starqltechnPkg` (Galaxy S9, China Snapdragon: display, UFS and Linux boot work there; Windows doesn't).
  - Memory map: the S9's, whose regions below `0xA0000000` match the S9+'s. The rest of the RAM comes from Qualcomm's RAM partition table in SMEM (`RamManagerDxe`): `0x80000000`–`0x13FFFFFFF` and `0x140000000`–`0x1FD5BFFFF`, available lengths as ABL uses, not the full length that once put U-Boot in Samsung's hypervisor area. Every region the S9+'s DT reserves is a reserved resource here too, and the DXE heap is at `0xA2000000` (see "RAM").
  - Display: `SimpleFbDxe` takes over ABL's 1440x2960 splash framebuffer at `0x9D400000`.
  - Storage: Qualcomm's `UFSDxe`, from the S9's firmware (`Binaries/starqltechn`).
  - UEFI variables live in RAM only (`PcdEmuVariableNvModeEnable`), so nothing is written to UFS.
  - `Drivers/CpuPerfDxe`: the CPU clusters and the L3 at a working speed for an OS that doesn't set them (Windows without Qualcomm's PEP), at ReadyToBoot and ExitBootServices. It writes the row index to each OSM block's perf state register (`0x920`), as Linux's `qcom-cpufreq-hw` and `osm-l3` do: silver and the L3 at their top, gold at 1996.8 MHz. The gold cluster is powered down in UEFI, so the driver starts CPU 4 through PSCI for the time it takes to set it. It logs the OSM tables and Qualcomm's `ClockDxe` view to RtLogDxe's log (`CpuPerfDxe:` lines; the DSC gives it the status-code DebugLib for that). See `windows-s9plus/README.md`, "Results", 2026-10-30.
  - `Drivers/KeyMapDxe`: Power as Enter and Bixby as Escape, so menus can select and go back (Qualcomm's `ButtonsDxe` sends them as scan codes 0x80 and 0x40).
  - `Drivers/RtLogDxe`: logs what an OS does with UEFI after ExitBootServices (ExitBootServices returning, SetVirtualAddressMap with the new addresses, every runtime service call) to Lineage's pmsg area of ramoops (`0xA13C0000`), in `linux-s9plus`'s diag format: read it from Lineage with `adb exec-out cat /sys/fs/pstore/pmsg-ramoops-0` and `linux-s9plus/debug/pmsg-unpack.py`. Before ExitBootServices it logs only the other drivers' DEBUG errors and ASSERTs (a status code hook; `APRIORI.inc` loads it just after the CPU, GIC and timer drivers, ahead of Qualcomm's), which otherwise reach only the screen. See `windows-s9plus/README.md`. It also logs the caller of ExitBootServices and the CPU's MMU registers, and catches synchronous exceptions, FIQs and SErrors that reach UEFI's vectors after ExitBootServices: it logs them and resets through PSCI (rEFInd's "Fault test" checks it). For anything but a Linux kernel it also arms the APSS watchdog (30 s) at ExitBootServices and stops it once SetVirtualAddressMap returns, so a loader that hangs resets the phone by itself. `build.sh MARK=0x<RVA>` makes it overwrite that instruction of WinPE's `winload.efi` at ExitBootServices with a marker that logs `!S9MARK` and resets. The log area is runtime data in the memory map (`MemoryMapLib`), not reserved memory: Windows' loader calls SetVirtualAddressMap in its own address space, which maps no reserved memory. Variable reads that succeed aren't logged, nor Windows' `MsVariablesSupportedTest` check, nor each step of a variable walk (only its end): every `bcdedit` call reads every variable, and WinPE's `startnet.cmd` makes hundreds. Writes are logged with their first 32 bytes. A line that repeats one of the last two is counted instead (winload reads `db`, `dbx` and the time hundreds of times), and the last 2 KiB are kept for resets, exceptions and the watchdog. After SetVirtualAddressMap it pets the watchdog on every runtime call if something has started it again, and a read of a missing Windows bugcheck variable (`BA57E015-…`) returns zeros, so a crashing kernel writes its stop code where the log shows it. `build.sh WATCHDOG=<s>` leaves the watchdog running into the OS instead, up to its 20-bit bite time (32 s); longer falls back to 30 s and stopping it. See `windows-s9plus/README.md`, "Results".
  - `Drivers/ScaledConsoleDxe`: Mu's `GraphicsConsoleDxe`, drawing through `ScaledGop.c`, a view of the screen scaled down by the largest whole number that keeps 80 columns (2 here: 720x1480, 90x77 characters). `build.sh` copies the upstream sources in and adds the one line that wraps the GOP, and fails if that line no longer applies. Only the text console is scaled; the logo and the framebuffer an OS gets stay native.
  - `FdtBlob/`: the mainline S9+ DT (from `linux-s9plus`), handed to Linux as the EFI DT.
  - `AcpiTables/`: ACPI tables for Windows: Silicium-ACPI's Snapdragon 845 set (SSDT, MADT, FADT, GTDT, FACS, PPTT, CSRT, DBG2, IORT) and our own DSDT (`DSDT.asl`, which `build.sh` compiles with iasl from Lineage's prebuilts): the CPUs, the GPIO controller (TLMM) and the microSD controller, with no PEP. It leaves UFS out, so Windows can't see or write the phone's storage. The DT stays installed alongside, and Linux keeps using it (`ACPI: Interpreter disabled`). See `windows-s9plus/README.md`.
  - `Drivers/UsbStartDxe`: the USB port ready for an OS's USB function stack (Windows' `ufxsynopsys`), at ReadyToBoot: the MAX77705 switch to USB, a stream match for USB's SMMU stream, Qualcomm's controller start and the VBUS override, as UsbLink found them (see "USB from UEFI"). Qualcomm's `UsbConfigDxe` puts the HS PHY in non-driving mode at ExitBootServices; UsbStartDxe's own handler, which runs after it (the DXE core signals a group's newest event first, so it's in `APRIORI.inc`, ahead of Qualcomm's drivers), puts the PHY back as it was.
  - `Application/UsbLink`: USB device mode from UEFI, through Qualcomm's `UsbfnDwc3Dxe`: a vendor-specific device (pid.codes' test IDs, 1209:0001) whose bulk OUT 0x01 is echoed on bulk IN 0x81, for 60 s, then a reset. It logs to `\EFI\S9\USBLINK.TXT` on the card. rEFInd's "USB link" entry; `usblink-echo.py` is the Mac's side (libusb and pyusb). See "USB from UEFI".
  - `Application/HypProbe`: after ExitBootServices, sets the EL1 registers an OS kernel does, one at a time, logging each step through RtLogDxe, to see what Samsung's hypervisor traps (nothing; an HVC never returns). rEFInd's "Hyp probe" entry.
  - `Application/SvamTest`: ExitBootServices and SetVirtualAddressMap the way Windows calls them (Linux never calls SetVirtualAddressMap here), then a PSCI reset; RtLogDxe logs whether they return. rEFInd's "SVAM test" entry; with "fault" as its options ("Fault test") it reads an unmapped address after ExitBootServices instead. `card.sh update` puts it in `EFI/S9`.
- `star2qlte.toml`: FD at `0x9FC00000`, 3 MB, gzip, boot image v1.
- `build.sh`: copies the package into a Mu-Silicium checkout and builds `out/Mu-star2qlte.img`. Runs on the Linux PC (`~/uefi/Mu-Silicium`, venv `~/uefi/venv`). Mu's tooling fetches its NASM package with NuGet, which needs `mono` (installed on the Linux PC). After installing it, refresh the dependencies once with `python3 Platforms/Samsung/star2qltePkg/DeviceBuild.py --update -t RELEASE` in the venv: `build_uefi.py` skips that step once `Build/` exists.
- `once.sh`: boots UEFI once with no buttons or fastboot, starting from Lineage with adb. It copies the image to `/cache/uboot/test/` and uses `freeze-test.sh`'s one-shot `bootcmd` and DRAM marker (see "Getting the log out" in the main README). UEFI runs no watchdog, so whatever it shows, end the test by holding Power and Volume Down; U-Boot then finds the marker and boots Lineage, and the script removes the override.
- `test.sh` + `fastboot-uefi.env`: RAM boot from U-Boot's fastboot. Needs a cold start (power off, then Power with Volume Down held, then Fastboot): after a warm reboot from Lineage, fastboot doesn't reach the Mac. It resets U-Boot's USB controller (dwc3 `DCTL`) before `bootm`, so the controller can't keep writing into memory UEFI now owns.

## U-Boot's handoff instead of ABL's

Mu-Silicium's ports expect ABL to load them. This one gets U-Boot instead, and that works (see "First boots"). Two things needed care:

- `bootm` moves exactly `image_size` bytes (the FD size) when it relocates an arm64 image, but the boot shim sits in front of the FD, so the FD's last bytes (as many as the shim is long) never arrive. `build.sh` fails unless those bytes are erase padding.
- U-Boot's fastboot leaves dwc3 running into the next stage (see the main README); `test.sh` resets it.

## First boots

Both on 2026-10-28, with `once.sh` from Lineage (U-Boot autoboot, not fastboot):

- RELEASE (`Mu-star2qlte.img`): the screen went black and stayed black. A RELEASE build prints nothing, so this was probably the same boot as the DEBUG one, but that's not confirmed.
- DEBUG (`TARGET=DEBUG build.sh`, `Mu-star2qlte-debug.img`): its log scrolled on the screen, then Mu-Silicium's logo, then the boot manager's "failed to find OS", which is expected with nothing EFI-bootable on the phone. It complained about USB storage on the way, as expected: USB doesn't work in the S9 port either. The log wasn't photographed, so it's unknown whether UFS came up.

The reset (Power and Volume Down) went back to Lineage through U-Boot's marker each time.

### microSD and UFS (S9Diag)

The card (`card.sh format`) has a GPT with a 1 GiB FAT32 ESP, `S9ESP`; the rest is free. UEFI boots `EFI/BOOT/BOOTAA64.EFI` from it: at first the UEFI Shell, whose `startup.nsh` ran `EFI/S9/S9Diag.efi`; now rEFInd (see "Boot menu (rEFInd)"). S9Diag leaves its report in the card's free space after the ESP, where `card.sh logs` reads it (`out/s9diag.txt`). Its first versions also tested raw writes, FAT writes and the keys; those tests are done and gone, and it now lists the whole disks, the tables UEFI hands an OS (ACPI, DT, SMBIOS; since v9), every file system, with what's on each that matters for booting, and the microSD controller's SDHCI registers (since v10: UEFI's SD driver ignores Present State, which never shows a card). First run, 2026-10-28:

- **UFS works.** All four LUNs, sizes as on the phone (LUN0 15604736 x 4096 bytes, LUN1/2 1024 x 4096, LUN3 15360 x 4096), and every GPT partition on them: 64 Block I/O devices besides the card's two. The LUNs are `VenHw(…)` paths, with Block I/O 2.
- **The card works for reading and raw writes**, as `VenHw(D1531D41-…)`, 124669952 x 512, removable, I/O alignment 4. Raw writes succeed and read back intact at any buffer alignment, even a 1-byte offset.
- **Writing files works** once the clock is fixed. At first every UEFI Shell redirect into a new file (`echo … >a file`) failed with Invalid Parameter, leaving an empty file, while S9Diag's direct FAT writes all worked. The cause was Silicium's `RealTimeClockLibNull`, which has no real clock behind it and returns 2019-01-*days since power-on*, so 2019-01-00 all of the first day. FAT stamps new files with that, but its `SetInfo` rejects day 0, and the Shell calls `SetInfo` right after creating each file. `star2qltePkg/Library/RealTimeClockLib` replaces it: the build's date and time (UTC on the Linux PC) plus the time since power-on, converted with EmbeddedPkg's `TimeBaseLib`. It affects every Mu-Silicium device that uses `RealTimeClockLibNull`.

Several of UFS's partitions are FAT (firmware), which is why S9Diag finds the card by its exact size (and `card.sh` by a tag file), and write nowhere else.

### ext4 (Ext4Pkg)

`build.sh` fetches edk2-platforms' `Ext4Pkg` and edk2's `RedfishPkg` (for `BaseUcs2Utf8Lib`) at pinned commits into `Mu-Silicium/Extra`, and the image includes `Ext4Dxe`. On 2026-10-28 it mounted `/cache` (`sda25`, LUN0 partition 25, where it lists `\uboot\os`: `lineage lineage20`), system (`/`), vendor, odm and data; data comes up read-only because its journal needs replay. Ext4Dxe never writes: `Write` always returns write-protected and it has no disk-write calls, whatever "read-write" its file system info says. It doesn't replay the journal either, so `sync` after copying anything to `/cache` that UEFI should see.

### Test loop

A cycle is `adb reboot`, Samsung's bootloader, U-Boot, UEFI, rEFInd and S9Diag, a reset, Samsung's bootloader again and Lineage's boot. The image skips the Shell's 5 s countdown (`PcdShellDefaultDelay`) and the 10 ms pause per line of the on-screen DEBUG log (`PcdFrameBufferDelay`), and S9Diag resets 2 s after it finishes.

### Boot menu (rEFInd)

The card's `EFI/BOOT/BOOTAA64.EFI` is rEFInd 0.14.2 (`card.sh` fetches the release zip once into `out/` and checks its published SHA-1), set up by `card/refind.conf`:

- Text mode: the menu is one vertical list, which the volume keys walk (its graphical menu puts OSes in a row, which needs Left and Right). Its text goes through the 2x console.
- It scans every file system UEFI mounts, internal (UFS, the card) or USB, except Android's system, vendor, odm and data, which never hold a loader and took most of its scan time. `/cache` is scanned.
- The UEFI Shell is a tool (`EFI/tools/shellaa64.efi`); S9Diag (`EFI/S9/S9Diag.efi`) is an entry of its own and the default after 20 s, so an untouched boot reports and resets back to Lineage.
- It logs what it scanned to `EFI/BOOT/refind.log` (UTF-16), which `card.sh logs` copies to `out/refind.log`.

First run, 2026-10-29: it listed S9Diag and the Shell, the only loaders on any disk, after scanning both FAT firmware partitions, the ext4 ones (system, vendor, odm, `/cache`, data) and the card; Power started S9Diag.

### Linux over EFI

rEFInd's "Mainline Linux" entry boots `linux-s9plus`'s kernel from the card's `EFI/linux` through its EFI stub: the uncompressed `Image` (an EFI application), with `initrd=` and `dtb=` loading the initramfs and the pstore DT from the card. It's the current diag build and command line (see "Getting the log out" in the main README; until 2026-10-30, the `freeze-h` build, kept in `out/linux-freeze-h`), so after 45 s it saves its log to pmsg and reboots, and U-Boot's marker brings back Lineage. `card.sh update` copies `out/linux/` (the kernel build's `Image`, `sdm845-samsung-star2qlte-pstore.dtb` and `initramfs.cpio.gz`) when it's there.

On 2026-10-29 it booted ("efi: EFI v2.7 by Project Silicium"), ran the initramfs (1.4 s), brought up the USB gadget (1.7 s) and saved its log at 46 s, the same as from U-Boot. The screen shows the same garbled picture as from U-Boot once the display driver takes over.

### Ubuntu on the card

The card's partition 2, `S9ROOT` (`card.sh root`: 16 GiB of ext4 from the first 1 MiB boundary after S9Diag's report area, type 8305 so vold leaves it alone), holds Ubuntu 26.04.1 LTS with Lomiri, Ubuntu Touch's shell, for the same kernel. It replaced Alpine 3.24 on 2026-10-30 (Alpine's installer is in git history). `linux-s9plus/ubuntu/install.sh` installs it from Lineage: Lineage runs Ubuntu's arm64 programs natively in a chroot on the card, as root, so apt runs package scripts and keeps owners (the Linux PC has qemu-user but no binfmt). The `ubuntu-base` tarball is pinned by SHA-256 and kept in `linux-s9plus/out/ubuntu`; apt fetches about 2 GB over the phone's connection (3.6 GB installed, 15 minutes). `install.sh update` installs new packages and redoes our files and settings. What the chroot needs on Lineage's 4.9 kernel:

- apt fetches as root (`APT::Sandbox::User`): Lineage only lets the `inet` group open sockets.
- `py3compile` and `py3clean` are stubbed out (diverted) for the install: the child Python's subprocess vforks spins in the 4.9 kernel, unkillable, and holds dpkg up until Lineage reboots. Python compiles what it imports anyway.
- No service starts (`policy-rc.d`), and dpkg skips its fsyncs.
- apt never installs a kernel, `linux-firmware` or snapd (`/etc/apt/preferences.d/s9`).

Ours, in `overlay/`:

- `s9-gadget` (`s9-gadget.service`, at sysinit): the test initramfs's USB gadget, "Galaxy S9+ Ubuntu" (root shell on `ttyGS0` through `serial-getty@ttyGS0` with autologin, NCM networking, the phone at `172.16.42.1` giving the Mac `172.16.42.2` from busybox's `udhcpd`). It sets the MAX77705's USB switch first (`i2ctransfer`), as the initramfs does. NetworkManager leaves `usb0` alone and runs Wi-Fi.
- sshd through `ssh.socket` on `172.16.42.1:22` only, root without a password (the "none" method, so BatchMode clients work): reachable only over the cable. `ssh.service` is disabled.
- `s9-diag` (`s9-diag.service`): with `s9test=diag` on the command line, feeds the watchdog from the start (systemd plus the wait overruns `watchdog.open_timeout=60`), waits 45 s, runs any `s9test=gpu`, `wifi` or `bt` test (stopping the display manager for the GPU's), saves failed units, sessions, mounts, USB, memory, the journal's warnings and the kernel log to pmsg (`s9-pmsg-save`), then reboots. `systemd-pstore` is masked: it moves the pstore records to the card and deletes them, and Lineage then finds no pmsg.
- `s9-bt-rebind` (`s9-bt-rebind.service`): restarts the Bluetooth chip when it misses its start at boot, as it does so far: if mgmt doesn't list `hci0` 20 s in, it unbinds `hci_uart_bcm` and binds it again, up to three times (see "Bluetooth" in the main README). The boot doesn't wait for it.
- lightdm logs `phablet` (no password; set one with `passwd phablet`) straight into Lomiri, with Lomiri's greeter behind it.
- `/etc/deviceinfo/devices/star2qlte.yaml`: the S9+ for `lomiri-session`'s `device-info`, by the device tree's model: a phone, portrait, grid unit 32. Lomiri draws at the grid unit over 8, and that scale has to divide 1440x2960 exactly: at 28 (scale 3.5) qtmir takes the 845.7-high screen for a new one and crashes in `PlatformScreen::makeCurrent`, over and over, with a black screen. 32 is scale 4: 360x740.
- No other disk gets mounted: a udev rule hides everything but `S9ROOT` from udisks (Lineage's UFS partitions, the ESP, Windows' NTFS), and ciborium, Ubuntu Touch's SD card automounter, which mounts the card's partitions regardless, is masked.

rEFInd's "Alpine Linux" entries boot it unchanged: they only name `root=PARTLABEL=S9ROOT rootwait rw` (the diag one with `s9test=diag`). The plain one keeps running, with its USB shell and SSH (see "USB to the Mac"). Both load the initramfs too, only for the firmware the built-in drivers want before root is mounted (the GPU's and Wi-Fi's): `rdinit=/none` names a file it lacks, so the kernel mounts `root=` and runs systemd. `install.sh` also copies that firmware from `linux-s9plus/out/firmware/tree` into `/usr/lib/firmware`. The journal is kept on the card (read it on the Linux PC with `journalctl --file`; the chroot's journalctl fails on Lineage's kernel).

On 2026-10-30, booted from U-Boot (`linux-s9plus/out/ubuntu-a/`, `ubuntu-b/`): the gadget reached the Mac in 15 s and SSH worked at 11 s of uptime, systemd reached "running" with no failed units, and lightdm logged `phablet` in at 6.6 s. Mir drives the panel over KMS (`msm_dpu`, DSI-1, 1440x2960 at 60 Hz, 69x142 mm) with frames in 36 to 58 ms, picks the phone layout itself (no pointer), and takes the touchscreen and keys. The owner saw the GUI and used it by touch. Not working: Bluetooth (see the main README), the speakers (headphones and mics are partly checked; see "Audio" in the main README), the modem, the camera; FUSE isn't in the kernel. The battery and charger work with mainline's own drivers, nothing added (`linux-s9plus/out/ubuntu-batt/`): the MAX77705's fuel gauge (`max170xx_battery`) gives charge, voltage, current and temperature, its charger (`max77705-charger`) shows USB online at 900 mA, and UPower and Lomiri's battery indicator read both. The "max77705-charger: Failed to locate of_node" line at boot is the MFD's own charger cell; the driver binds to the tree's `charger@69` instead. Apps render on the GPU (`linux-s9plus/out/ubuntu-gpu/`): Wayland clients get freedreno's FD630 through EGL, `maliit-server` holds the render node, and `vkgears` runs at the panel's 60 Hz with the GPU's clock scaling to 520-710 MHz. Mir's warning "Failed to bind EGL Display to Wayland display, falling back to software buffers" is only about `wl_drm`, which Mesa has dropped: Mir then enables linux-dmabuf (version 5, with feedback naming the GPU), which Mesa uses instead. Brightness works with patch `0008` (`linux-s9plus/out/ubuntu-bright/`): the panel registers `/sys/class/backlight/ae94000.dsi.0` (0 to 255, non-linear, 191 at boot), the owner saw even steps at 255, 128, 32 and 0, and repowerd (Ubuntu Touch's power daemon, which `install.sh` installs) moves it from Lomiri's slider.

App windows used to get buffers 16 times too big, and memory ran out within a few minutes of use: the kernel's OOM killer took the browser's `QtWebEngineProcess`, then Lomiri and `maliit-server`, with 4.2 GB in shmem, all of it unevictable (the GPU's buffers). qtmir gives a phone panel the output scale grid unit over 8 (4 here, `displayconfigurationpolicy.cpp`), and Lomiri's own UI toolkit takes its grid unit from that scale, so the scale has to stay. But Lomiri draws at a device pixel ratio of 1 and sizes app windows in physical pixels (`xdg_toplevel.configure(1440, 2864)`), while Mir tells clients `wl_output.scale(4)`, so Qt drew each window at scale 4 on top: Morph Browser made four 5760x11456 buffers of 264 MB each (`WAYLAND_DEBUG`), about 1.1 GB the moment it opened, and the on-screen keyboard took 569 MB. Fixed (2026-10-30, `linux-s9plus/out/ubuntu-scale/`): `linux-s9plus/ubuntu/client-scale.cpp`, preloaded into Lomiri (a `lomiri.service` drop-in setting `LOMIRI_BINARY`, and our own greeter entry), makes Mir's three scale events to clients (`wl_output.scale`, `wl_surface.preferred_buffer_scale`, `wp_fractional_scale_v1`) say 1 while Mir and Lomiri keep 4. Clients now draw 1440x2864 buffers, and the browser holds 90 MB of GPU memory instead of 1000 MB (314 MB of shmem in all, against 1342). The owner saw Lomiri and the browser at their usual size, with touch landing right. Setting the output scale to 1 instead (by grid unit) shrinks Lomiri to a quarter, its toolkit's grid unit falling to 8. Lomiri also saves the display configuration, scale included, to `~phablet/.cache/lomiri/00.edid` (the panel has no EDID) when it stops, and loads it over qtmir's policy at start: delete it with Lomiri stopped after any change to the scale.

### USB from UEFI (UsbLink)

Works (2026-10-29): the Mac enumerates UsbLink at high speed and `usblink-echo.py` gets 1 to 512 bytes echoed back in about 4 ms. What it took, all in `UsbLink.c` for now:

1. The MAX77705's D+/D- switch: Samsung's `MuicDxe` opens it at init, so UsbLink calls MuicDxe's own protocol to set it to USB first (its second function is the chip's SetPath, path 1, no This).
2. The SMMU: the controller's first DMA (its first Start Transfer) stopped the phone, with no exception and no watchdog bark. The apps SMMU has no stream match for USB's SID (0x740) and faults unmatched streams: `HALIOMMU`'s attach of `\_SB_.USB3-0` reports success but adds nothing (Mu-Silicium's S9 build also stubs out its MDP, SDC2, SDC4 and UFS0 setup). A bypass S2CR reads back as fault (Samsung's hypervisor), and a context bank of UsbLink's own, identity mapped, still stopped the phone; pointing USB's stream at the SD card's context bank (its S2CR, from the group matching SID 0xA0) works.
3. Control transfers: `UsbfnDwc3Dxe` answers nothing itself but SET_ADDRESS's DCFG write. The client sends every status stage: a zero-length IN after SET_ADDRESS and SET_CONFIGURATION, and a zero-length receive on EP0 once a control read's data has gone.
4. Speed: the event loop has to stay quiet. Saving the log or printing for each event made the Mac time out the status stages and reset the port.

`DetectPort` still says Not Ready (VBUS goes to the MAX77705, not the PMIC the driver asks); UsbLink sets the VBUS override in QSCRATCH as Lineage's kernel does, and the driver's attach sets it again. For the hunt UsbLink can also trace the driver's register accesses (it patches the driver's MmioRead32/MmioWrite32) and its `gBS->Stall` calls (`TRACE_DRIVER`), catch the watchdog's bark (SPI 0, 10 s before the bite) and record where the CPU was, and copy the driver's own errors into its log. The fixes for the switch and the SMMU are in `UsbStartDxe` now (UsbLink still echoes with it in, finding the stream already matched), and WinPE uses the port too: a shell over USB, see `windows-s9plus/README.md`.

### USB to the Mac

Works after a warm reboot from Lineage (2026-10-30, `linux-s9plus/out/usb-d/`): Alpine's gadget reached the Mac 19 s after the reboot, `ssh root@172.16.42.1` ran a command, and the serial shell on `/dev/cu.usbmodemstar2qlte1` answered. Booted straight from U-Boot (`freeze-test.sh`, which now recognises Alpine's gadget and tries both), and over UEFI: rEFInd's "Alpine Linux (diag)" through `once.sh` (`out/usb-e/`), with the current kernel, which also brought up cpufreq and Wi-Fi's firmware there.

Until then the gadget never reached the Mac (`/sys/class/udc/a600000.usb` stayed `not attached`, from U-Boot and from UEFI, cold start or not). Samsung's kernel opens the MAX77705's D+/D- switch when it shuts down or reboots, and the chip runs off the battery, so it stays open whatever boots next; the test initramfs sets it back to USB (see "The freeze" in the main README), and now `s9gadget` does too (`s9gadget: MAX77705 USB switch set (i2c-14)` in the kernel log). The first run after that fix (`out/usb-c/`) reached the Mac and had the serial shell, but no SSH: Alpine's `busybox` has no `udhcpd`, so the Mac got no address.

Tooling from the hunt: `once.sh` only talks to the S9+ (it picks its adb serial, so another phone on the Mac can't pass for Lineage coming back) and takes `OFF=1` (power off; with the cable in, the phone comes back on through U-Boot with no Lineage kernel and no buttons), `REFIND=` (rEFInd's default entry for the run, via `card.sh default`) and `DTB=`; `build.sh` takes `DROP=` (drivers to leave out), and, for Windows tests, `PLATFORMTYPE=WP` (Qualcomm's drivers told Windows is booting) and `ERRATA="PSCI_MEMPROTECT_FAILING …"` (Kernel Errata Patcher fixes NapaliPkg leaves off), each with its own output name.

### RAM

The first Linux boot over EFI saw 3.5 GiB of the 6. Qualcomm's RAM partition table was right (S9Diag reads it), but `MemoryMapLib` had Samsung's SEC Debug area (`0xA1400000`) as system memory without the tested attributes: it stayed out of the memory map but held its address space, so `RamManagerDxe`'s single `AddMemorySpace` for `0xA0000000`–`0x13FFFFFFF` failed and that 2.5 GiB was never added. It's a reserved resource now, like SMEM, and so are the other regions there that the S9+'s DT reserves (`0xA0000000`, `0xA0B00000`, `0xA1100000`, ramoops at `0xA1300000`, `0xA1C00000`, RMTFS, `0xFF000000`), which keeps UEFI from allocating in them now that the range is RAM; ramoops also holds pstore and U-Boot's marker. UEFI now hands an OS 5907 MB, and Linux reports `Memory: 5640096K/6210292K available` (from U-Boot: `5535804K/6248192K`).

Below `0xA0000000`, the S9's map treated the regions the DT reserves for hyp, XBL, AOP, TZ, QSEECOM, camera, IPA, the modem, Venus, the DSPs, SPSS and Samsung as free memory, and put its DXE heap at `0x96200000`, over SLPI and two of Samsung's. UEFI and the EFI stub then put things there: Linux reported `failed to reserve memory` for `mpss@8e000000`, `memory@97800000` and `memory@99c00000`, which the modem's or a DSP's firmware would later overwrite. All of them are reserved resources now, and the DXE heap (same size) is at `0xA2000000`, in RAM the DT leaves free. UEFI hands an OS 5586 MB, and Linux boots with no reserve warnings: `Memory: 5454092K/5881368K available` (2026-10-29). The remaining ~80 MB against U-Boot is the S9's 87 MB "Kernel" region at `0x80000000`, which UEFI keeps reserved and the DT leaves free.

Those were the mainline DT's regions. Against the DT Lineage runs on (`hwinfo/running.dts`), the map still handed out four that it reserves: the AOP command DB (`0x85FE0000`, boot services data), Samsung's IPA, GPU and camera firmware (`0x8DAE9000`–`0x8DFFFFFF`), Samsung's TIMA log (`0x9F800000`, the S9's "FV Region", which nothing uses when U-Boot loads UEFI) and two gaps in Samsung's RKP area (`0x9FF8C000`, `0x9FFD0000`–`0x9FFF6FFF`). Linux kept out of them anyway, since it reads the DT; Windows has only the memory map. They're reserved now, and UEFI hands an OS 5579 MB (2026-10-29).

## Why not U-Boot's own UEFI

U-Boot's `bootefi` can already start GRUB, systemd-boot or a kernel's EFI stub, which may be enough for Linux over EFI. It has no ACPI tables, so no Windows, and UniXNU's boot chain expects Mu-Silicium (`UniXNU.efi` → DarwinBoot → XNU).

## Limits

- Mainline Linux doesn't freeze after all: only the screen stops updating, at about 0.9 s when the display drivers probe, and USB gives a shell after a cold start (see "The freeze" in the main README). So Linux over EFI can give a usable system.
- Windows needs ACPI tables. The image has Silicium-ACPI's Snapdragon 845 set and the S9+'s own DSDT (CPUs, GPIO and microSD controllers) since 2026-10-29; WinPE boots with them and sees the card (see `windows-s9plus/README.md`).

## Next

1. Build (`build.sh`): done.
2. Boot once (`once.sh`): done, reaches the boot manager. UFS and the card work (see "microSD and UFS").
3. Keys: done. S9Diag's key test (first thing it runs, 180 s countdown) showed what Qualcomm's `ButtonsDxe` sends: Volume Up and Down as the Up and Down arrows, Power as `SCAN_VOLUME_UP` (0x80), Bixby as scan code 0x40, so nothing sent Enter. `star2qltePkg/Drivers/KeyMapDxe` wraps every Simple Text Input instance and turns Power into Enter and Bixby into Escape; confirmed on 2026-10-29 (Power read as char 0x0D, Bixby as scan 0x17).
4. Boot menu: works. Volume Up held during the UEFI log opens Mu's boot menu (Internal Storage, USB Storage, FFU, Mass Storage, Power Off, Exit); the volume keys move and Power picks. "Internal Storage" (`MsBootPolicy`) boots the first file system that isn't on USB and has `\EFI\BOOT\BOOTAA64.EFI`, which today is only the card, so picking it ran the Shell and S9Diag. It doesn't list disks one by one, so the menu across SD, USB and `/cache` is rEFInd's (see "Boot menu (rEFInd)"). Its text was tiny at first (8x19 glyphs drawn one to one on 1440x2960); `ScaledConsoleDxe` now draws the text console at 2x (confirmed 2026-10-29).
5. U-Boot menu entry: done. `uboot-s9plus/android/install.sh out/Mu-star2qlte-debug.img uefi star2qltePkg/FdtBlob/sdm845-samsung-star2qlte.dtb` puts it in `/cache/uboot/os/uefi/`; U-Boot's `abldtb select` finds no matching DTB in the image and uses `saved.dtb`, the mainline DT, which UEFI ignores. Lineage stays the default. Tested from a cold start (Volume Down at the warning screen, `uefi`), through rEFInd to Alpine.
6. Linux over EFI: done from the card's ESP (see "Linux over EFI"), with the full RAM and the firmware's regions kept free after the memory map fixes (see "RAM"). Alpine runs from the card's `S9ROOT` (see "Alpine on the card"), with its USB shell and SSH reaching the Mac (see "USB to the Mac").

## Plan: multi-boot from microSD, USB and internal storage, and netboot

In progress. What Mu-Silicium has on other Snapdragon 845 phones, and what the S9+ still needs:

| Piece | State | Work |
|---|---|---|
| microSD | Works: boots from the card, reads and writes | Done |
| Internal storage | Works: all UFS LUNs, and `/cache` and the other ext4 partitions read-only through `Ext4Pkg` | UFS LUN0 has no free space (Android fills it), so no new partitions: loaders and kernels go on `/cache` (600 MB), the way U-Boot uses `/cache/uboot/os` |
| Boot menu | rEFInd on the card lists every loader on the card, UFS and USB file systems (see "Boot menu (rEFInd)"); the side keys work (`KeyMapDxe`) | Loaders to list: Linux on the card, something on `/cache` |
| USB host | Works on the OnePlus 6, Mi 8 Pro and Mi Mix 2S, which add `XhciDxe` and `XhciPciEmulationDxe` (`Binaries/generic`); the S9 package leaves both out | Add them. The open question is the MAX77705 USB-C chip: it has to put the port in host mode and supply VBUS, which Samsung's `CcicDxe` may or may not do. A powered hub or dock avoids the VBUS half |
| Network | `NetworkPkg` (SNP, DHCP, PXE, HTTP boot) is in the tree but not in the image; Wi-Fi has no UEFI driver | A USB Ethernet adapter on USB host: edk2-platforms has a UEFI driver for ASIX AX88179; iPXE drives CDC-NCM/ECM adapters (most RTL8153) itself through UEFI's USB I/O |
| Netboot | | iPXE (netboot.xyz's arm64 EFI build, or a local server on the Linux PC with DHCP and HTTP) from the card or `/cache` |

Fallback for netboot without USB host: U-Boot already runs a USB gadget that reaches the Mac after a cold start, and U-Boot can boot over network (TFTP/PXE, or `bootefi` an EFI app) through gadget Ethernet. That works only with a cable to a computer, not on a plain network.
