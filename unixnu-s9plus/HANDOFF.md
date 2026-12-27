# Handoff: iOS (UniXNU) on the S9+, 2026-11-28

This page is where to pick up. The iOS 27 work is recorded in `docs/ios26-27.md` (every boot by name, logs in `out/logs/`).

## Where it stands: iOS 27.2.1 (24B156)

- **The OS:** iOS 27.2.1 (24B156) for iPhone12,1, the board's only OS profile (`board.toml` `os_profile`,
  `UniXNU-star2qlte/profiles/os/ios-27.2.1-24B156`). The kernel is plain arm64 xnu-12377 running arm64e userland, with the kexts'
  PAC rewritten. iPadOS 17.7.11 (21H461) was retired on 2026-11-28; the record below this section is its history.
- **Boot chain:** Mu-Silicium UEFI (`../uefi-s9plus`) → rEFInd → `S9Log.efi` → `UniXNU.efi` → DarwinBoot → XNU, all on the
  microSD card's ESP (`card.sh`), with the card entry `xnu-ios27` (the menu's default). By hand: `README.md`, "Booting by hand".
- **Partitions (LUN 0, 4 KiB blocks; re-laid out 2026-11-28):** #29 `userdata` ends at 8264447 (unchanged). #31 `unixnu-sysos`
  (8264448–9772799) holds the SystemOS cryptex, read only. #30 `unixnu` (9772800–15604702) is the APFS container with System
  (sealed, read only), Data and User; `s9rootwrite=2` lets the kernel write it. #32 `unixnu-data` is gone.
- **USB, pairing and the shell (root73–root81):** the Mac sees an iPhone about 2 min 40 s after the restart, and it pairs with no
  tap (`make-pair-record.py`, `pair-sync.py`). `./dev-ssh.sh` is a root shell over USB (s9devd in mtmergeprops's place,
  `/private/var/s9dev` on the Data volume). Runs: `USB=1 END=1 ./timed-run.sh <name>`; each ends with `dev-clean.sh`, which keeps
  #30's space from running out.
- **Speed and tools (2026-11-28, `docs/ios26-27.md` "A: speed on 24B156" and "B: debug tools on 24B156"):** the entry
  `xnu-ios27-fast` (top CPU steps with the thermal limit, governor off, queued UFS reads) reaches the shell ≤132 s after adb,
  against 161 s before. With `USB=1`, `klog-watch.sh` streams the kernel log into `<name>.klog.txt`, so pmsg is needed only for
  early boot and panics. `/private/var/s9dev/bin` has `s9klog`, `s9sysctl`, `s9ioreg` and `s9log`. `dev-ssh.sh --reboot
  lineage|ios|menu|ENTRY` ends a run into the next boot (the request survives the power-off reset in misc's last block; `menu` untested). Still open: the governor's step changes (they hung `a-clk`), SGIs (still
  polled), and debugserver (Mac lldb attaches to `s9spin` over usbmux, `m4-ios27-b-dbg2`). A run also leaves a token on the card, so its end reaches Lineage even when a reset loses DRAM (works in b-dbg2).
- **Writing #30:** `root-put.sh NOW.img NEW.img` from a fresh copy (`adb exec-out cat /dev/block/sda30`, hash checked), edited
  on the Mac (`hdiutil attach -nomount`, `mount -t apfs -o nobrowse,noowners`). Each write needs the owner's approval.
- **Open:** touch (the HID dext and the System volume's hash mismatch), the GPU probe (no 24B156 binding), the crash loops in
  the reports, and `deleted`'s SIGILL on `retab`. See `docs/ios26-27.md`.

## The iPadOS 17 (21H461) record (retired 2026-11-28)

What follows is how iPadOS 17.7.11 got to the home screen, USB, Wi-Fi and the shell. Its entries (`xnu-use`, `xnu-dev` and the
rest), #32 and its 21H461-only scripts are gone; git history before 2026-11-28 has them. Much of the method carried over to iOS 27.

### Where it stood

- **Boot chain:** Mu-Silicium UEFI (`../uefi-s9plus`) → rEFInd → `S9Log.efi` → `UniXNU.efi` → DarwinBoot → XNU (iPadOS 17.7.11 profile, `ipados-17.7.11-21H461`, iPad7,1). All of it is on the microSD card's ESP (`card.sh`).
- **Logs:** XNU's console and panic reports go to the pmsg zone (0xA13C0000) and are read back from Lineage as `/sys/fs/pstore/pmsg-ramoops-0`. `./timed-run.sh <name>` does one boot and writes `out/logs/<name>.xnu.txt`.
- **Boot speed (2026-11-20):** the iPad reaches the Mac's USB 65 s after leaving adb, launchd's hello at 43 s of uptime (was 66 s): the code-signature read runs on six threads (`s9-cs-native4k-parallel.patch`) and small UFS reads are queued in seven slots (see "Boot speed").
- **Thermals (2026-11-20):** a thermal limit (75 °C trip) and a load governor run the CPU clusters on every entry (`Sdm845Thermal.cpp`; `therm1`, `therm2`). An idle iPad now sits at ~45 °C, against 64–72 °C at the top step (see "Thermals and power").
- **Wi-Fi (2026-11-21, `wifi1`..`wifi6`, `join1`..`join3`): milestones 1–3 done.** PCIe0, Samsung's firmware, msgbuf, the WPA2 join and DHCP are all ours (`Sdm845Wifi.cpp`, `s9wifi=6`, now in `xnu-dev` and `xnu-use`), polled. `join2` got a lease and ssh from the Mac over Wi-Fi. `join3`: `WIFI=1 ./dev-ssh.sh` works, so milestone 4 is done with the cable in (see "Wi-Fi").
- **Battery (2026-11-21):** the MAX77705 fuel gauge and charger are read every 10 s over bit-banged I2C (TLMM 33/34), read only, logged as `s9batt:` lines and published as an `IOPMPowerSource`; powerd and SpringBoard take it (`batt1`, see "The battery").
- **By hand (2026-11-21):** U-Boot menu `ipados` → rEFInd `S9Log.efi` → UniXNU `xnu-use` (the default). See `README.md`, "Booting by hand".
- **Keys and battery (2026-11-21, `keys1`, `batt2`):** `Sdm845Buttons.cpp` reads Volume Up (PM8998 GPIO 6) and Bixby (GPIO 19) over SPMI next to the PON (RT_STS bit 0, active low; UEFI leaves them as inputs). Volume Up is report 2 bit 2, and Bixby asks for a Home press (`native_hid_input_command`, no longer gated on legacy transfers). The PON's USB_IN bit (RT_STS bit 2) goes to `Sdm845Battery.cpp`, which reads at once on a change and uses it for ExternalConnected. Top-off (CHG_DTLS 3) is full, not charging. iOS takes the plug from `AppleRawExternalConnected`, not ExternalConnected: `keys1` had "AC Power" with "Raw External Connected": false and no bolt, `batt2` has "Raw External Connected": true and "Show Charging UI": true. In `keys1` 8 Bixby presses became 6 Home presses; SpringBoard's reaction wasn't in the syslog (it stops when the cable is pulled). Not yet seen: the cable-out state as iOS shows it (powerlog has no battery rows; raw disk reads are refused, EPERM), and Power + Volume Down under iOS.
- **GPU recovery breaks the display for good (`pair2`, `batt2`):** after a "GpuRecoveryVictim", every backboardd command buffer fails "NotImplemented(MadeBeforeRecovery)" (1102 in `batt2`): the status bar flickers, Settings freezes and the display keeps redrawing (~30 swaps/s). The kernel saw no GPU hang or restart. The Metal plugin doesn't rebuild pipelines made before a recovery.
  - **The chain** (metal2vulkan's README, "A lost device"): Turnip declares the VkDevice lost; metal2vulkan makes a new one, fails the command buffers in flight (`GpuRecoveryVictim`) and refuses every object made before (`NotImplemented(MadeBeforeRecovery)`: pipeline states, textures, heaps). Metal's objects survive a recovery, so CoreAnimation never remakes them. In `boot1` the recovery came before CoreAnimation had its pipelines, and the display carried on.
  - **Around display power changes:** `pair2` 8 s after the display went off, `boot1` during a backlight change, `batt2` 1 s after a Home press among several `request_power_change` toggles. The kernel counted no hang, fault or restart, and the GPU had been idle ~30 s, so Turnip's loss is a failed kernel call (`turnip-darwin-kmd.patch`: submit, ring space, wait fence, BO map/free, or GetStatus).
  - **Turnip's log now reaches the syslog** (`patches/mesa/mesa-log-syslog-on-apple.patch`, recorded in `scripts/data/adreno-compiler-inputs.json`; both uncommitted in the UniXNU checkout): lines start `TU:` (seen in `sleep1`). Rebuilt with it: Turnip, the plugin and `owner-trust.bundle` (`make-owner-trust-bundle.py`), `s9-gpu-addon.bin` (the old one is `s9-gpu-addon.bin.nov15`), absentd's and the devroot's bundles (both binaries unchanged), the payload.
  - **`sleep1`** (`xnu-sleep`: a Home press every 150 s, 8 times, Auto-Lock 2 minutes; `experiments/gpu-sleep.sh`): 8 presses, 20 display power changes, **no recovery in 22 minutes**, no panic. So display sleep alone doesn't trigger it; `batt2` also had the owner in Settings and pressing keys.
  - **`mix1`** (`xnu-sleep`, `experiments/gpu-mix.sh`: SpringBoard killed 1 s after each Home press or display-off seen in the syslog, 16 times in 9 minutes, then idle to 22 minutes): **no recovery**, no `TU:` line, no panic. Before the two recoveries, `pair2` had gamed, duetexpertd and assistantd busy and `batt2` Settings, Spotlight and kbd (the owner typing?); memory pressure was higher in `mix1` than in either. Not reproduced hands-off yet: the next by-hand session that breaks names the call in `<name>.syslog.txt` (`grep TU:`).
- **Debug loop (2026-11-20):** `USB=1 ENTRY=xnu-dev ./timed-run.sh <name>` also collects crash reports and a probe over a root shell, and `./dev-ssh.sh` is that shell while iOS runs (see "The debug loop over USB"). A run with a `SHELL_SCRIPT` now ends once the script is done: `end1` (snapshot.sh) took 6 minutes instead of 16 ("Ending a run").
- **RAM:** XNU gets a 3.5 GiB window from 0x1_0000_0000 (`board.toml [payload.adt] owned_memory_size`). S9Log reserves the panic buffer (0xAA000000, 512 KiB) and the UFS DMA buffer (0xAA100000, 1 MiB) below 4 GiB.
- **Milestone 3 (storage and root):**
  - Done: launchd runs from the restore ramdisk under Apple's APFS (`m3-rd3`).
  - Done: XNU reads UFS read-only and publishes `disk0`…`disk0s29`, with reads hash-verified (`m3-ufsblock1`, `m3-ufshash1`). The timer fix that made this work is `m3-sched8`, with `cpus=1`.
  - Done (2026-11-11): the OS image on UFS is the root, SystemOS is mounted, dyld maps the shared cache, and the OS's own launchd runs its boot tasks (`m3-root1`..`m3-root8`, see "The OS image as root" below). With a Data volume in RAM and the boot-manifest hash (`m3-data1`..`m3-data3`, "The Data volume" below), launchd gets through both mount phases and starts about 200 processes, SpringBoard among them. SpringBoard, mediaserverd and liveactivitiesd then crash in a loop (signal 5). The cause is `failed to find the main CADisplay` (`m3-sb1`): iOS has no display device, so the next piece is UniXNU's GopFramebuffer.
- **Milestone 3, the lock screen (2026-11-11, `m3-aks3`; on eight cores `m3-smp2`, about twice as soon):** SpringBoard runs and draws the lock screen about 8 minutes after power-on on one CPU: the clock and date on a black wallpaper (frames 9–13, lit pixels in 430–1429 × 8–515). About 25 s later iOS turns the lock-screen display off (frame 14, all black) and nothing redraws, since there's no input to wake it. SpringBoard's main thread then idles in `UIApplicationMain`'s run loop. See "The lock screen" below.
- **The home screen (2026-11-11, `m3-hid2`):** on eight cores, timed Home presses through an in-kernel HID device wake the lock screen and unlock it (no passcode), and SpringBoard shows the home screen in portrait (seen on the phone). The layout is scaled wrong: iOS lays out an iPad Pro 12.9" (iPad7,1, 2732×2048, 4:3) on a 1440×2960 panel (about 1:2.06). See "Input" below.
- **Partitions (carved 2026-10-31):**
  - #29 `userdata` is 24.8 GiB. Lineage boots, with `/data` at 24G.
  - #30 `unixnu` (8264448–9748223) holds `out/root-image/unixnu-os.img`.
  - #31 `unixnu-sysos` (9748224–10554623) holds `unixnu-systemos.img`.
  - #30 and #31 are typed APFS and their hashes were verified from flash. iOS will see them as `disk0s30` and `disk0s31`.
- **Milestone 4 (touch):** the S6SY761 answers XNU on i2c11 (`m4-touch3`). No input driver yet. The plan is in commit 4689cc0.

## The OS image as root (2026-11-11)

UniXNU is fast-forwarded to upstream `6b24c06` (2026-11-11; the old head is the branch `s9-pre-merge-2026-11-11` in `../UniXNU`). The board builds against it unchanged. What was added for the root, with the card entry `xnu-root` (`-v cpus=1 s9ufsblock=1 s9rootauth=1`, no initrd):

- **Root by UUID:** `board.toml [payload.adt] root_match_volume_uuid` is the OS volume `04769D26-...`. With no `rd=`, `IOFindBSDRoot` waits for it, and it is `disk1s1` on `disk0s30`.
- **Trust caches:** `out/trust/os-root.trustcache`, the OS and SystemOS trust caches from `out/root-image/ipsw/` bundled with UniXNU's `scripts/bundle-ipsw-trust.py`. Its SHA-256 is the profile's pin (`7416ca4f...`). The payload: `./unixnu build payload --trust-cache ../unixnu-s9plus/out/trust/os-root.trustcache`. It has no ramdisk, so the `rd=md0` entries need the old payload, saved as `out/payload-ramdisk-m3.img`.
- **Root authentication and SystemOS:** `star2qlte_defconfig` turns on UniXNU's owner-root chain (`SOURCE_STORAGE`, `OWNER_ROOT_AUDIT`, `OWNER_ROOT_TRUST`, `OWNER_CACHE_MOUNT`, `OWNER_CACHE_STARTUP`, `OWNER_UNION_SYSTEMOS`). The board's answer is `native_verified_block_root_authorized` and `native_verified_block_volume_device` in `UniXNU-star2qlte/package/Sdm845UfsProbe.cpp`. **It is weaker than UniXNU's VerifiedRoot:** it accepts the OS and SystemOS volumes by UUID, on partitions 30 and 31 of the read-only `Sdm845UfsBlock`, with `s9rootauth=1`, and hashes nothing. `volume_device` waits up to 15 s for the volume, because the caller doesn't retry.
- **Runs** (logs in `out/logs/`):
  - `m3-root1`: APFS mounts `disk1s1` as root, then `panic: rootvp not authenticated after mounting` (no `system-volume-auth-blob` or `root-snapshot-name` in the ADT). mockfs steps aside (step 5 of the old list).
  - `m3-root2`: root accepted (`s9rootauth: root disk1s1 ... accepted`), then `offline owner SystemOS mount failed: 80`: the SystemOS volume wasn't published yet.
  - `m3-root3`: with the wait, SystemOS is `disk2s1` after 101 ms and mounts, and `load_init_program` loads `/sbin/launchd` from the OS image. Two `shared_region ... check_np ... vm_shared_region_start_address() failed` lines, then nothing until the watchdog (about 15 s later). No panic, so launchd hasn't exited.
  - `m3-root4`: the same with SystemOS unioned on `/`.
  - `m3-root5`: with `exec-log=1` (`UniXNU-star2qlte/patches/xnu/s9-exec-log.patch`, UniXNU's macOS exec-log ported to xnu-10063, plus a line for every `shared_region_map_and_slide_2_np`): `exec: pid 1 launchd`, dyld's two failed `check_np`, then nothing. dyld never asks to map the shared cache, and no process is exec'd or exits for the remaining ~15 s, so launchd is stuck inside dyld before the cache is mapped.
  - `m3-root6`: with `exec-log=2` (`patches/xnu/s9-dyld-trace.patch`: pid 1's lookups, dyld's load address, a watcher on launchd's threads; and `Sdm845UfsBlock`'s read counters once a second): not a hang. dyld opens the shared cache's subcaches (`dyld_shared_cache_arm64.01`, `.02`, ...) one every 4 to 5 s while the block driver streams #31 at about 15 MiB/s (3850 blocks a second, no errors, nothing stuck), and launchd's thread is running (state 4) the whole time: XNU's 4 KiB code-signature cache reads each file whole. RtLogDxe's watchdog cut it off at 30 s.
  - `m3-root7`: `s9wdog=240` (board code feeds the APSS watchdog from XNU for that long, then stops, so a hang still resets; its 20-bit counters can't be set past 31 s). dyld got further, then `panic: "AMFI: No PMGR?"` (ConfigurationSettings.cpp:235): AMFI's developer-mode latch waits for an `ApplePMGRNub`.
  - `m3-root8`: `/defaults vmm-present = 1` in the ADT (`board.toml`, as UniXNU-sheng does) makes AMFI treat the board as a virtual platform. dyld reads all 54 subcaches (about 190 s, 680k blocks), then `map_and_slide_2_np: 54 files, 62 mappings, kr 0`, and launchd runs: `hello, launchd`, `Darwin Bootstrapper Version 7.0.0`, its boot-args, `fsck` (skips the OS container, exit 0), then `mount-phase-1`: `data volume missing`, `failed to get filesystem entry at: /filesystems/fstab`, `failed to get boot manifest hash`, and `mount` exits 66, which launchd panics on (`mount[3] exited`).

## The Data volume (2026-11-11)

- **The image:** `UniXNU-star2qlte/scripts/make-data-ramdisk.py` builds `out/data/data-ramdisk.img`. It is a 192 MiB dense APFS image holding one volume, `Data`, with UUID `5D3C4405-980B-4E57-8E69-242B5F017425`. Its contents are the OS image's `private/var` without `staged_system_apps`, plus first-boot directories and Setup marked done. Keep this file: a rebuilt image has a new UUID, and the defconfig pins the UUID. The payload carries it as its ramdisk: `./unixnu build payload --trust-cache ../unixnu-s9plus/out/trust/os-root.trustcache --data-ramdisk ../unixnu-s9plus/out/data/data-ramdisk.img`. The card gets it as `Payloads/scratch-data.img`.
- **The defconfig** adds `OWNER_BOOT_MANIFEST`, `OWNER_DATA_MOUNT`, `NATIVE_RAM_BLOCK` and `OWNER_DATA_VOLUME_UUID`. With `SOURCE_STORAGE`, UniXNU's libRamBlock isn't linked; the board answers its hooks itself.
- **The board** (`Sdm845UfsProbe.cpp`):
  - `native_verified_block_manifest_sha384` gives each owner volume an identity digest: SHA-384 over a fixed domain, the volume's UUID and its image's SHA-256. This digest is not a verification.
  - A second, writable `Sdm845UfsBlock` serves the payload's RAMDisk (`/chosen/memory-map`). It is created only with `s9rootauth=1`.
  - `native_ram_block_volume_seed` returns that disk's APFS `Data` volume.
  - `doSynchronize` succeeds on both instances.
  - `native_ram_block_gpu_addon` is a stub that returns no GPU addon.
- **Runs:**
  - `m3-data1`: the manifest digests work, but the Data mount through XNU's `md0` fails: `nx_is_mount_valid: md0 invalid fsindex`, then `panic: offline scratch Data mount failed: 2`. md0 is a BSD-only device, so it has no IOMedia and APFS has no container on it.
  - `m3-data2`: with the RAM `Sdm845UfsBlock`, Data is `disk1s1` and mounts on `/private/var`. `mount-phase-1` and `-2` pass ("data volume missing, but not required"; there is still no fstab node, and that's tolerated). launchd's boot tasks run, and xpcproxy starts the daemons, up to SpringBoard. Every write transaction then fails with `tx_flush ... sync/barrier failed: 45`, because the base class's `doSynchronize` answers unsupported.
  - `m3-data3` (`exec-log=1 s9wdog=420`): no write errors. About 200 processes start (lockdownd, backboardd, bluetoothd, CommCenter, locationd and others), and launchd restarts the crashing ones until the watchdog bites at about 420 s. SpringBoard, mediaserverd and liveactivitiesd each exit 14 times with signal 5 (`reason 2:5`, a userspace trap), and the console shows no reason ("Too many corpses being created"). The most likely cause is the missing display, GPU and audio hardware: there is no IOMobileFramebuffer, no AGX and no audio driver. This is not confirmed.

- **On UFS (`xnu-data`, GPT #32 `unixnu-data`, 4 GiB at block 10554624):** `s9datapart=1` serves the partition as a writable `Sdm845UfsBlock` (the only blocks it writes; LUN 0 reads zeros there), seeded once from Lineage with `out/data/data-4g-seed.img` (`make-data-ramdisk.py --partition`, volume UUID `72BFBCFA-0FD9-4B87-8163-B7684FE779E1`, named by `s9datauuid=`). The GPT before and after is in `out/carve-backup/`.
  - `m3-pdata3`: the container came up writable, but the kernel predated `s9datauuid`, so the mount waited for the RAM image's UUID and panicked ("offline scratch Data mount failed: 2").
  - `m3-pdata4`, rebuilt: the log was lost (below), but #32 changed. The container's checkpoint went from xid 4 (the seed) to 489, and about 30 MB were written past the seed. Data persists. The second boot's lsd time is not measured yet.

## CPU clocks (2026-11-13, `m3-cpu1`)

- **UEFI leaves the big cluster (CPUs 4-7) at its lowest step, 825 MHz,** and the little cluster at 1612 MHz (step 15 of 18). OSM holds the tables: domain 0 runs 300-1766 MHz, domain 1 825-2803 MHz.
- **`s9cpufreq=99`** (`Sdm845UfsProbe.cpp`, `cpuFreq`, run as `Sdm845UfsBlock` starts) writes each cluster's top step to OSM's perf-state register, as Linux's qcom-cpufreq-hw does; voltage is done in hardware. A busy loop then runs at 2649 MHz on CPU 7. The `s9cpu:` lines log the tables and the steps.
- **Third boot from the kept Data**, against `m3-ulog2`: the Apple logo at 80 s (100), the lock screen at 95 s (120), the home screen at 115 s (235; the Home presses now start 40 s after the second frame instead of 140). The whole run took 246 s, against about 650.
- `xnu-data` and `xnu-smp` have it. Since 2026-11-20 a thermal limit and a load governor run the clusters after this (see "Thermals and power"); `s9cpufreq=99` is only the starting step.

## Touch (2026-11-13, `m4-touch4`..`m4-touch9`)

- **The driver:** `s9touch=4 sheng-touch-hid=1` (`Sdm845TouchProbe.cpp`, `driver`/`touchMain`). It is s6sy761.c's power-on and interrupt handler, polled:
  - the S2DOS05's LDO2/LDO3 stay on;
  - it sends TOUCH_FUNCTION (0x30, word 1) and SENSE_ON (0x10);
  - a thread reads events (0x60, then 0x61 for the rest) over bit-banged pins 31/32 while pin 120 is low;
  - each frame goes to `HidInputProbe.cpp`'s touch globals (seqlock) and NativeHidInput's sink.
  
  Coordinates are 0..4095 on both axes (PANEL_INFO). Several fingers are reported.
- **The digitizer usage pair** (`HidInputProbe.cpp`, sheng's `digitizerPairGuard`, ported) was the missing piece. Without it backboardd dropped every report: in `m4-touch7`, 188 scripted swipe reports were accepted and the frames went only from 19 to 21. With it (`m4-touch8`) the frames went from 12 to 60, and the page moved on screen.
  - `s9touchfake=<s>` injects seven right-to-left swipes that long after the driver starts (hands-off).
- **`m4-touch9`, a finger:** it works, with severe lag. The display is most of the lag: each frame is a 17 MB software copy (`sheng-fb: copy`) taking either about 55 ms or about 400 ms, and there is no GPU. Only 85 chip events were seen, all within one minute, though the screen was being used. Whether the chip goes quiet after a while is unknown; the event log has no timestamps yet.
- **The framebuffer copy:** UEFI's scanout buffer was mapped as Device memory (`mapDeviceMemoryWithIndex(..., kIOMapInhibitCache)` in UniXNU's `drivers/GopFramebuffer/NativeLegacyDisplay.cpp`). With `fb-wc=1` it is write-combined. That change is in UniXNU's GopFramebuffer checkout (git-ignored here), and its diff (with fb-noflush, the frame log and the dpu- arguments) is kept as `UniXNU-star2qlte/patches/gop-framebuffer.diff`. Against `m4-touch8`, `m4-fbwc1` copied a frame in 44-69 ms (avg 52), where before it took 51-419 ms (avg 230); swaps by 180 s rose from 60 to 97. `xnu-data` and `xnu-smp` have it. What's left is the 17 MB copy itself (about 390 MB/s) and CPU rendering. Scanning out the compositor's surface directly (the driver's `directOn` flip) would need MDSS programming.
- **Where a frame's time goes** (`m4-perf1`: scripted swipes, `s9swap:` lines, the swap timeline at 180 s and 240 s):
  - from one swap to the next takes 140-600 ms;
  - submit to done takes 70-115 ms, of which the copy is about 50 ms; the rest is mapping the 17 MB source and the D-cache clean and invalidate of it before the copy;
  - the compositor renders the next frame only after a swap retires, so render and copy add up.
  
  The monitor's per-frame scan of the whole uncached scanout buffer (and its 48-line map) now needs `s9fbscan=1`.
- **Big cores only** (`m4-big1`: CPUs 1-3 deleted from the DT, so CPU 0 plus the four 2.8 GHz cores): submit to done fell to 74 ms, but boot times and frame counts were about the same. Reverted; there is no AMP in this kernel (the BCM2837 board config: one cluster, no `__ARM_AMP__`), though ArmCpu and UniXNU's DT builder (`unixnu,cluster-type`) would pass E/P through.
- **The per-frame cache work** (`fb-noflush=1`): the compositor's surface is mapped cacheable (WIMG 0x2) from 4 KiB pages, not one contiguous run. With the copy reading it through the cache, the clean and invalidate before the copy aren't needed. Submit to done fell from 94 ms to 74 ms. `fb-async=1` (the copy on a thread call, the swap retired early) doubled the copy time, so no entry uses it now.
- **Direct scanout** (`dpu-scanout=2 dpu-ctl-flush=0x1018 dpu-boot-iova=0x9d400000 dpu-boot-stride=0x1680`, entry `xnu-data`; `m4-dpu2`, `m4-dpu3`):
  - The display's two VIG pipes (MDP 0xae01000 + 0x4000/0x6000, each fetching a 720-wide half) read the compositor's surface itself, so no frame is copied.
  - The MDP's SMMU streams (0x880, 0xc80) use context bank 0. UEFI leaves it translating with its MMU off. `Sdm845UfsProbe.cpp`'s `dpuSetup` gives it a stage-1 table: a 1 GiB identity for the boot buffer, and four 32 MiB windows at 0x10000000 that `native_ufs_dpu_map` fills with a surface's pages. It watches for faults for 50 ms and undoes everything on one.
  - A flip is a CTL0 flush (+0x1018), and it latches in about 16 ms (the panel runs in video mode at about 60 Hz).
  - In `m4-dpu3`: three surfaces mapped, no map failures and no SMMU faults. The `s9direct:` line every 60 s carries the counts.
  - **Not yet seen with a finger on it.** `m4-dpu3` had no touches, so whether the picture is right (the halves in order, no tearing) is still to be checked by eye.
- **Where frames go now:** the copy and its cache work are gone, and a frame costs what the CPU takes to render it (150 ms and up). Rendering at half size (720 x 1480, pixel-doubled) would cut that about 4x but blur it. The real fix is the GPU (next section).

## The GPU: Adreno 630 (scope, 2026-11-13)

UniXNU already ships a GPU stack for sheng (SM8550, Adreno 740):
- `UniXNU/drivers/Adreno740` is the kernel driver (17k lines with its tests): rings, BOs, VM, submit, user client, fences and preemption.
- `UniXNU/drivers/AdrenoMetal` is Metal over metal2vulkan and Mesa's Turnip, with a Darwin kernel backend in `patches/mesa/turnip-darwin-kmd.patch`.
- sheng's board code (`unixnu-ref/sheng/package/GpuPowerProbe.cpp`, 2.4k lines) supplies the power, firmware, memory and display hookup. The GMU sequence comes from `unixnu-ref/sm8550-common/kits/Sm8550Platform/ShengGmu.c`.

The S9+ side is already proven. Mainline Linux on this phone runs the A630 under Turnip (Vulkan 1.3) and Freedreno (GL 4.6), with no faults; see the top-level `README.md`, "The display". The firmware is on the phone:
- `/vendor/firmware/a630_sqe.fw` and `a630_gmu.bin`;
- the signed zap shader, `/vendor/firmware_mnt/image/a630_zap.mdt` + `.b00`-`.b02`, joined by `linux-s9plus/pil-squash.py`.

TrustZone accepts the zap shader at 0x8c415000.

**What carries over unchanged:**
- **Userspace:** Turnip takes the chip id and GMEM size from the kernel (`info->chip_id`, `info->gmem_bytes`). The only A740 case is one `chip_id == 0x43050a01` check. A630 is chip id 0x06030001, gpu_id 630, with 1 MiB of GMEM. The userspace builds (`build-adreno-metal-plugin.py`, `build-adreno-metal-bridge.py`) default to arm64 iOS 17.0, and `OriginalAcceleratorABI.h` is the iOS 17 IOAcceleratorES base.
- **Most of the kernel driver:** BOs, the VM and its user client, submit, the fence waits, the pool and the trace.

**What has to be written for the A630 (Linux's `a6xx_gpu.c`, `a6xx_gmu.c` and `a6xx_hfi.c` are the reference):**
1. **Power:**
   - GPUCC at 0x5090000: the CX GDSC and the GMU and CX clocks;
   - RPMh votes for the GFX and MX rails, using the arc levels from cmd-db (reserved memory at 0x85fe0000);
   - the GPU's OPP table: 180-710 MHz in mainline's `sdm845.dtsi`.
   
   The S9+ has no RPMh driver in XNU yet. It is the largest new piece of board code.
2. **The GMU:** A630's GMU is the legacy kind. The driver copies `a630_gmu.bin` into its ITCM and DTCM itself, and it speaks HFI v1 (Linux's `a6xx_hfi_start_v1`). This replaces `ShengGmu.c` and the `NativeAdrenoGmu*` glue, which are A7xx-only.
3. **The zap shader:** load it through SCM PAS (PAS id 13; `pas_init_image`, `mem_setup`, `auth_and_reset`). The SMC calls are the same as sheng's; only the image and the region differ.
4. **Hardware init and the CP:**
   - the A630 clock-gating table;
   - UCHE and VBIF (A630 has a VBIF where A7xx has a GBIF);
   - the CP protect list;
   - the SQE load and CP_ME_INIT.
   
   These replace `NativeAdrenoA740HwInit.h`, `NativeAdrenoCpInit.cpp`, `NativeAdrenoPwrup*` and `NativeGpuPerfCounters.h`.
5. **The GPU SMMU** (`5040000.iommu`, qcom,adreno-smmu, SMMU v2): it is not the display's SMMU. Check how much of `NativeAdrenoSmmu*` fits; the context bank layout is the same family as SM8550's.
6. **Preemption:** off. Linux has none for A6xx either. Run one ring (the driver's board policy chooses the mode).
7. **Interrupts:** the GPU is SPI 300 and the GMU SPI 304/305. Polling the fences would do for a first light, as touch does now.

**Order, each step checkable from the log alone:**
- **G0:** read the GPUCC, GMU and RBBM registers as UEFI leaves them.
- **G1:** GDSC and clocks on, the GMU booted and answering HFI.
- **G2:** the zap shader, the SQE and CP_ME_INIT, then one ring of NOPs (read pointer = write pointer). This is the point Linux reached first.
- **G3:** the owner client and `NativeTurnipSmoke`.
- **G4:** Metal composition into the direct-scanout surfaces.

G1 and G2 are where the risk is. G3 and G4 are mostly a rebuild of sheng's pieces for chip 630.

**G0 result** (`m4-gpu0`, 2026-11-13; `package/Sdm845GpuProbe.cpp`, `s9gpu=1` in `xnu-data`, called from `Sdm845UfsBlock::start`; reads only, each stage gated on the clocks and power its registers need): UEFI leaves the GPU entirely off.
- **GCC:** `gcc_gpu_cfg_ahb_clk` and `iref` are on. `memnoc_gfx` (0x80004220) and `snoc_dvm_gfx` (0x80000001) are off, and neither GPLL0 GPU vote is set.
- **GPUCC:** PLL1 is unconfigured (mode, L and alpha all 0). `gmu_clk_src` is root off. `cx_gmu` and `cxo` are off. The CX and GX GDSCs are both collapsed (0x222001: SW_COLLAPSE set, PWR_ON clear).
- So the GMU, the GPU SMMU and the GPU core were not read. G1 starts from nothing.
- **cmd-db** (0x85fe0000) is intact: version 1, slaves 3, 4 and 5. The ARC slave has `cx.lvl` 0x30000, `mx.lvl` 0x30010, `ebi.lvl` 0x30020 and `gfx.lvl` 0x30050, each with 32 bytes of level data. These are the arcs the GMU's votes need.

**G1, the first writes:**
1. Turn on GCC's `memnoc_gfx` and `snoc_dvm_gfx`, and the GPLL0 GPU votes (0x52004 bits 15 and 16).
2. Turn on the CX GDSC: clear SW_COLLAPSE in 0x106c and poll PWR_ON.
3. Set `gmu_clk_src` to 200 MHz from GPLL0 (Linux's table) and turn on `cx_gmu` and `cxo`.
4. Read the GMU and the SMMU (the G0 stages 3 and 4).
5. Load `a630_gmu.bin` into the ITCM and DTCM, release the CM3, and poll `GMU_CM3_FW_INIT_RESULT`.

**G1a** (`s9gpu=3`):
- **`m4-gpu1`:** the bus clocks were enabled before CX. `memnoc_gfx` and `snoc_dvm_gfx` kept CLK_OFF, and the probe stopped.
- **`m4-gpu2`:** CX first, as Linux does. The CX GDSC came on (0xf8228000). `memnoc_gfx` (0x4221) and `snoc_dvm_gfx` came on after it. `gmu_clk_src` took source 6 with divider 2 (200 MHz), and `cx_gmu` (0x4ff1) and `cxo` came on: "GMU side up". The GMU's registers then read back (the CM3 in reset, no HFI, the always-on counter running).
- **The SMMU read:** the first read of the GPU SMMU (0x5040000) never returned. Nothing came after the GMU lines, `Sdm845UfsBlock::start` never finished, there was no UFS log, and DRAM decayed over the reset. The SMMU read now needs `s9gpusmmu=1`. G1b needs it: the A630 GMU firmware wants a dummy page at its address 0x60000000 (Linux's `a6xx_gmu_memory_probe`), through the GPU SMMU's stream 5, and its log and HFI buffers go there too.
- **`m4-gpu3`..`m4-gpu7`, a thread of its own:** a thread made with `kernel_thread_start` in `Sdm845UfsBlock::start` ran its first lines (on CPU 1 or CPU 5) and was never seen again. `IOSleep (5000)` never returned, nor did a 10 s spin on `mach_absolute_time`, even after `thread_bind` to CPU 0. The UFS driver's own watchdog and media threads are made the same way and run. Not understood. Since `m4-gpu8` the probe runs directly, at the end of `Sdm845UfsBlock::start`, after those threads have started.
- **cmd-db vs Linux:** cmd-db gives `gfx.lvl` at 0x30050, but Linux's `a6xx_gmu_rpmh_init` hard-codes 0x30080 as the third PDC command's address for the A630. Check which arc 0x30080 is before copying that.

**G1b, as Linux does it for the A630:**
1. The RSCC (the GMU window + 0x23000 × 4, dword offsets) and the PDC (0xb280000, its sequencer at 0xb480000), programmed as `a6xx_gmu_rpmh_init` does.
2. RPMh start: `GMU_RSCC_CONTROL_REQ` bit 1, wait for the ACK, then for `RSCC_SEQ_BUSY_DRV0` to clear.
3. `a630_gmu.bin` (at most 32 KiB) written to the ITCM (0xc00).
4. The boot config, `HFI_QTBL_ADDR`/`INFO`, the AHB fence range (0xa/0xa0) and `CM3_CFG` 0x4052.
5. Release `CM3_SYSRESET` and poll `CM3_FW_INIT_RESULT` for 0xbabeface (firmware version at DTCM + 0xff8 up to 0x20010004).

The firmware comes from Lineage's `/vendor/firmware`. It goes in `out/` (git-ignored), and the build would embed it.

**The SMMU, read (`m4-gpu9`..`m4-gpu12`):**
- **Losing the log:** the probe used to run before `startDataBlock`, so nothing could copy the log to UFS, and the reset wiped DRAM (`m4-gpu9`). It now runs after `startDataBlock`, and `native_s9_ufs_log_flush` (`Sdm845UfsProbe.cpp`) copies the log to UFS before each risky read.
- **What reads:** sCR0 (0x200626, USFCFG 1), sGFSR (0), CBAR 0, the SMRs and S2CRs, and the context banks at 0x8000 + 0x1000·n.
- **What stalls:** the ID registers 0x20 and 0x24 (`m4-gpu10`, `m4-gpu11`). That CPU stalls, and boot stops in `Sdm845UfsBlock::start`. Mainline Linux on this phone does read them (SMMUv2, stage 1 only, 5 groups, 5 banks), so something still differs.
- **State as UEFI leaves it** (`m4-gpu12`): all 5 groups invalid with S2CR fault (0x200ff), all 5 banks off.

**G1b works** (`m4-gpu13`, `s9gpu=4`):
- **SMMU:** stream 5 goes through context bank 0, stage 1, with a table mapping a 64 KiB buffer at GMU address 0x60000000: dummy page, HFI table (+0x4000), log (+0x8000), debug (+0xc000).
- **RSCC and PDC:** programmed as Linux does, with cmd-db's gfx arc 0x30050. The RSC stop and wake were both acknowledged.
- **Firmware:** 32 KiB in the ITCM, read back intact. After the CM3 release, `CM3_FW_INIT_RESULT` read 0xbabeface within 100 us (firmware version word 0, so the old handshake).
- **No faults:** cb0 FSR 0x400, which is only the format field; sGFSR 0.
- **The early resets** in `m4-gpu12` and `m4-gpu13` (about 60-80 s, no panic) were a hand restart: the green bar is the normal boot screen. Leave runs alone; they come back by themselves.
- **Firmware in the build:** `build-sdm845-ufs-probe.py` assembles `gmu-firmware.S` (`.incbin` of `unixnu-s9plus/out/firmware/a630_gmu.bin`, empty without it) into the archive.

**G1c works** (`m4-gpu32`, `s9gpu=4`): INIT (firmware HFI version 0x10070000), FW_VERSION, PERF_TABLE, BW_TABLE and TEST all answered. GPU_SET was acked in 100 us, SPTPRAC is on (0x28), and the first RBBM reads came back (status 0x1; `RBBM_SW_RESET_CMD` reads 0xdeafbead).
- **The bug was a mismatched alias on the CPU side.** HFI used a write-combined mapping of the buffer while the kernel's cacheable mapping still held lines. The CPU read back its own queue writes, but the GMU saw the queue as it was at setup (empty), and we never saw the GMU's writes. HFI now goes through the cacheable mapping, with `dc civac` over the buffer after each write and before each read (`gmuSync`). `s9gpuwc=1` brings the old alias back.
- **What found it** (`m4-gpu24`..`m4-gpu31`), all from the GMU's TCMs over the host window (ITCM at dword 0xc00 = CM3 0x0; DTCM at dword 0x1c00 = CM3 0x40000; registers at CM3 0x81000 + 4·(d − 0x5000)):
  - **Faults:** NMI, HardFault, BusFault and UsageFault go to 0xcd4, which writes a crash record at DTCM 0x41e00 (magic 0xdead5aab: registers, SCB copy at 0x41ecc) and raises CM3_FAULT (GMU2HOST bit 23). The early counting stubs (0x41200) are only for boot.
  - **Trace:** `0x1818(event, arg)` logs `arg << 8 | event` to a 128-entry ring at DTCM 0x42000 (count at +0, timestamps at +0x204). The probe prints the last 48 entries after a failed INIT.
  - **Interrupt lines:** the firmware sets `HOST2GMU_INTR_EN_0`..`3` to 0x1, 0xfe, 0xff0000 and 0xff000000. The HFI doorbell (bit 0) is IRQ 36 (0xe5c, dispatcher 0x1e54, queue reader 0x24f8, which works on Linux's queue-header layout in place). OOB requests (bits 16-23) are IRQ 38 (0xfec).
  - **The red herring:** an OOB request before INIT trips the assert at 0x1944. The power-state stack at DTCM 0x40038 is built only by INIT's handler (0x2e68 → 0x2784 → 0x3a50). So the GPU_SET liveness check after a failed INIT always crashes the GMU; that crash says nothing about INIT.
  - **Proof it read our memory:** `s9gpuqhdr=16` moved the firmware's queue pointer (DTCM 0x400d8) from 0x60004018 to 0x60004040. It read the table but never wrote rx_request (a 0x55 sentinel), even with INIT queued before the CM3 started (`s9gpuprefill=2`).
  - **Ruled out:** the GMU's own caches (`ICACHE`/`DCACHE`/`SYS_BUS_CONFIG` read back 1) and the register order (it matches `a6xx_gmu_fw_start`).

**G2: the CP runs** (`m4-gpu34`, `s9gpu=5`, `gpuCp`):
- **Setup:** a 64 KiB GPU buffer at GPU address 0x40000000 through SMMU context bank 1 (SMR 1 = stream 0, the GPU's; bank 0 stays the GMU's). It holds the SQE microcode (`a630_sqe.fw` without its first dword, built in like the GMU's), an 8 KiB ring at +0x8000 and a scratch page at +0xc000. Before the start, Linux's `hw_init` register writes for an A630 (no clock gating, no CP protect, no UBWC).
- **Results:** after `CP_SQE_CNTL=1`, `CP_ME_INIT` was consumed (rptr = wptr = 9) in 200 us, with RBBM idle, no CP fault and no SMMU fault. A `CP_MEM_WRITE` of 0xc0ffee01 to the scratch page landed. So the microcode, the ring and the GPU's memory path all work, still in the GPU's reset (secure) mode.
- **`RBBM_SECVID_TRUST_CNTL`:** writing it (Linux's fallback without a zap shader) stalled the probe in `m4-gpu34`. Boot never went on, though the watchdog thread ran to 480 s. TZ guards it, so it is now behind `s9gpusecvid=1`, off by default.
- **Firmware:** `out/firmware/` (git-ignored) now also holds `a630_sqe.fw` and the zap shader `a630_zap.mdt` + `.b00`..`.b02`, from Lineage's `/vendor/firmware` and `/vendor/firmware_mnt/image`. `a630_zap.mbn` is those joined by `linux-s9plus/pil-squash.py`, and is built in.
- **`RBBM_SW_RESET_CMD` reading 0xdeafbead** didn't matter: the CP started anyway.

**G2 is complete with the zap shader** (`m4-gpu44`, `zapLoad`, sheng's `zapAndSecure` ported):
- **TZ authenticated the zap shader.** PAS 13: `init_image` (4-5 INTERRUPTED resumes), `mem_setup` (0x8c415000, 0x1000 bytes), the copy of the one relocatable segment, `auth_and_reset`; all four returned 0.
- **The CP left secure mode.** After that, `CP_SET_SECURE_MODE 0` was consumed in 1 ms, and a non-secure `CP_MEM_WRITE` landed (0xc0ffee03). No CP fault, no SMMU fault; GCC, GPUCC (GX 0xf8222000, CX 0xf8228000), the GMU and RBBM all answer.
- **Where the metadata goes:** uncached and unmapped during the call, in mainline's `ipa_fw_mem` at 0x8c400000, inside UEFI's "IPA and GPU" reserve (`s9gpuzapmeta=` moves it). A contiguous buffer below 4 GiB couldn't be allocated (`m4-gpu36`, -7). With an ordinary contiguous buffer at 0x107e92000 (`m4-gpu37`), the `init_image` result was lost to the log ring (below). So whether this TZ needs it below 4 GiB is untested.
- **Knobs:**
  - `s9gpuzap`: 0 off, 1 through `init_image`, 2 through the copy, 3 (default) through `auth_and_reset`;
  - `s9gpusecure=0` skips the secure-mode switch;
  - `s9gpuverbose=1` adds a 2 s wait, then reads GCC, GPUCC, the GMU and RBBM after the zap.
- **Lost logs (`m4-gpu37` to `m4-gpu43`):** these looked like hangs right after the zap steps, and I chased clocks and a delayed freeze. In fact iOS booted on each time. `xnu-log.py` keeps the first 16 KiB and rings the rest, so the boot's later output (about 93 KB in all) overwrote the probe's last lines: look for `[... N bytes lost to the ring ...]` before believing a log ends. From `s9gpu=5` the probe now asks the watchdog to end the run 5 s after it (`native_wdog_stop_after`; `s9gpustop=<s>`, 0 = off). A run then takes about 100 s instead of 7 minutes.

**The rest of `hw_init`, and the GPU interrupt** (`m4-gpu45`, 2026-11-14; values from Linux v6.12's `a6xx_catalog.c` and `a6xx_gpu.c`, offsets from `a6xx.xml`, cross-checked with zeta's A660 table in `unixnu-ref/zeta/package/ZetaA660HwInit.h`). Each piece is on by default; set its boot-arg to 0 to turn it off:
- **Clock gating** (`s9gpuhwcg`, `a6xx_set_hwcg`): GMU CGC mode 0x20202, delay 0x10111, hysteresis 0x5555, then the 105 writes of `a630_hwcg` with the SP clock (`GPU_GMU_GX_SPTPRAC_CLOCK_CONTROL`, GMU dword 0x80) off. `RBBM_CLOCK_CNTL` went from 0 to 0x8aa8aa02. Only `HYST_RB_CCU0..3` (0x100-0x103) read back differently: 0xf00 for 0x40f00, because bit 18 doesn't read back on this chip.
- **UBWC** (`s9gpuubwc`): Linux's defaults, since it has no A630 case (highest bank bit 15, swizzle 6). RB, TPL1 and SP read 0x4 and UCHE reads 0x400000.
- **CP protect** (`s9gpuprotect`): `CP_PROTECT_CNTL` 0xb and the 32 entries of `a630_protect_regs`, with the last one (0x11c00, the infinite span) in slot 31. All read back, and `CP_PROTECT_STATUS` stayed 0.
- **`RBBM_INT_0_MASK`** (`s9gpuintmask`): `A6XX_INT_MASK` = 0x3d0e242.
- **Afterwards:** `CP_ME_INIT`, both secure and non-secure `CP_MEM_WRITE`s, the zap shader and `CP_SET_SECURE_MODE 0` behave as in `m4-gpu44`, with no CP or SMMU fault.
- **The interrupt, polled:** a6xx_submit's fence, `CP_EVENT_WRITE` `CACHE_FLUSH_TS | IRQ`, wrote its value and set `RBBM_INT_0_STATUS` bit 20. SPI 300 (INTID 332, read from `GICD_ISPENDR`, which XNU leaves disabled) showed pending. After `RBBM_INT_CLEAR_CMD`, both cleared. So a real handler only has to enable 332 and do what `a6xx_irq` does.

**G3a: the CP through Adreno740's ring** (`m4-gpu46`, `s9gpu=6`, now set on `xnu-data`; `s9gpu=5` keeps the hand-written ring):
- **The driver's code:** `NativeAdrenoRing` replaces the probe's ring on the same 8 KiB, with its fence page (msm_rbmemptrs) at scratch +0x800.
  - `build-sdm845-ufs-probe.py` copies `NativeAdrenoRing`, `NativeAdrenoPreempt` and `AdrenoPM4` from `S9+/UniXNU` and applies `package/NativeAdreno-*.patch` to the copy. `build-sdm845-ufs-block-bindings.py` puts the objects in the archive.
  - `NativeAdreno-a6xx-fence.patch` is zeta's idea redone for this driver revision, because zeta's own patch no longer applies. `useA6xxFence()` makes the fence `CP_EVENT_WRITE CACHE_FLUSH_TS | IRQ`, and framed submissions get a6xx_submit's CCU invalidates with no thread control or context entry.
  - The driver is built from that copy, not staged as a component: star2qlte doesn't include it, and its `Sm8550Platform` dependency isn't checked out.
- **Result:** attach programmed `CP_RB_CNTL` 0x20a (rptr write-back on) and `CP_RB_RPTR_ADDR`. `CP_ME_INIT`, the secure `CP_MEM_WRITE`, the zap, `CP_SET_SECURE_MODE 0`, the non-secure write and the interrupt test were fences 1 to 6. Each `wait` completed, and the CP's rptr shadow matched `CP_RB_RPTR`. Every scratch value landed, with no CP or SMMU fault.

**G3b: the owner-client path runs on the A630** (`m4-gpu51`, `s9gpu=7`, now set on `xnu-data`). This follows zeta's A660 path (`unixnu-ref/zeta/package/GpuPowerProbe.cpp`, mode 9 and `clientRound`):
- **The context:** Adreno740's own GPU context takes bank 1 with ASID 1 and its 11 kernel buffers. That includes the two 4 MiB preemption records, which were allocated contiguously without trouble. The table has 48 input bits and 36 output bits.
- **The CP:** it runs on the context's buffers (SQE at 0x380000, ring at 0x200000, memptrs at 0x300000). Fences 1-6 completed, as in G3a.
- **The round:** `native_adreno_publish` published the accelerator. Two kernel connections (open type 0x4147) each did query, device info (chip 0x06030001, 1 MiB of GMEM at 0x100000, VA from 4 GiB with 0xffff00000000 bytes), two BO allocations, GPU and CPU maps, then a framed submission of three `CP_MEM_WRITE`s. Each got its fence (7 and 8), the timestamp and `clientClose`. Both read back 4 of 4 dwords, with no CP or SMMU fault, and opens and closes balanced 2/2.
- **Build:** `build-sdm845-ufs-probe.py` copies all of `UniXNU/drivers/Adreno740` and the ArmSmmu4K, AdrenoPM4 and AdrenoFirmware kits. It applies `package/NativeAdreno-*.patch` to the driver and `package/<kit>-*.patch` to each kit, compiles every unit (except the Client, Service and Accelerator units, as sheng and zeta do), and archives only what the probe's symbols reach (19 units). The GMU units sheng needs don't compile without `ShengGmu.h` and aren't needed. `build-gop-legacy-display.py` drops its "absent" stubs for whatever the closure defines (`native_adreno_fences*`).
- **What it took, run by run:**
  - **ID registers** (`ArmSmmu4KIo` in the probe): ID0-ID2 are answered from mainline's dmesg on this phone, because reading them stalls. ID0 0x48001e05: S1TS, SMS, 15-bit SIDs, 5 SMRs, CTTW clear (non-coherent walk). ID1 0x20000005: 4 KiB pages, 8-page global space, 5 banks. ID2 0x5511: the 4K and 64K granules, 48-bit VA (UBS), 36-bit IAS and OAS. Mainline printed "48-bit VA -> 36-bit IPA" and page sizes 0x61311000. `NativeAdreno-gpu-context-io.patch` adds `NativeAdrenoGpuContextBringupIo`, which takes the board's accessor.
  - **`m4-gpu47`:** the streams were refused as busy. A free S2CR here reads 0x200ff (fault type, CBNDX 0xff), not 0x20000. `ArmSmmu4K-fault-slot.patch` (zeta's) treats any fault-type S2CR as free.
  - **`m4-gpu48`/`49`:** the second route (SMR2 = stream 1) was dropped. Its write read back 0, and after it the S2CR writes of fault type were ignored, as Linux's `arm-smmu-qcom.c` says this firmware does. Streams 0 and 5 work. The context now takes one route, slot 1 to stream 0 (the same patch: equal slots and streams mean one route; `s9gpuslot2`/`s9gpusid2` set a second).
  - **`m4-gpu50`:** `BoMap` returned `kIOReturnBusy` because 0x10004000 (sheng's older round) lies in the kernel table's first preemption record. The round now maps at 4 GiB + 16 KiB.
  - **Other patches:** `NativeAdreno-a630-sqe-iova.patch` moves the SQE from 1 MiB to 3.5 MiB, out of the A630's UCHE GMEM window (1-2 MiB). `NativeAdreno-xnu10-gpu-role.patch` covers this kernel's missing `task_get_gpu_role`: every task counts as allowed. `NativeAdreno-fences-unpublished.patch` makes `native_adreno_fences` answer "no GPU work" before a publish, so the display doesn't wait on a GPU that isn't running, which is most boots.
  - **Weak imports from sheng's board and kernel** (`iokit_physical_descriptor_close_notify`, `native_pmap_user_mappings`, `native_gpu_dcvs`, `boot_log_export_put`): the probe defines them to answer as absent, because the static kernel link refuses undefined weak symbols.
- **The timestamp doesn't move.** Both rounds read 4586286 (0x45fb2e), the value `CP_ALWAYS_ON_COUNTER` already held at the G0 read. Linux reads it on the A630 only under `GMU_OOB_PERFCOUNTER_SET`, or uses the GMU's always-on counter. Turnip needs a running timestamp.

**G3c, the timestamp and the interrupt** (`m4-gpu52`, `m4-gpu53`; both are on by default at `s9gpu=7`):
- **The timestamp now moves** (`timeProbe` in `Sdm845GpuProbe.cpp`, before the publish).
  - Over 1 ms, `CP_ALWAYS_ON_COUNTER` (0x980) didn't move at all, even inside an acked GMU PERFCOUNTER vote (legacy bits: set 17, ack 25). The power counter was enabled and `RBBM_PERFCTR_CNTL` was 1. It reads a different frozen value each boot (4586286, 4604164, 4604130).
  - The GMU's always-on counter (GMU dwords 0x5088/0x5089) moved by 19272, which is 19.2 MHz.
  - The timer uses `NativeAdrenoTimeGmu`: the driver's byte offsets 0x14220/0x14224 are this GMU's 0x5088/0x5089, and the probe's `timerRead` sends offsets ≥ 0x1000 to the GMU mapping.
  - `s9gputime=0|1` forces the GMU or the CP counter; the default picks whichever moves.
  - The two rounds read 25125311 and then 25771004.
  - hw_init now also enables the GMU power counter (`POWER_COUNTER_SELECT_0` bit 5, `POWER_COUNTER_ENABLE` 1), as `a6xx_hw_init` does.
- **The interrupt is live** (`gpuIrq`; `s9gpuirq=0` turns it off).
  - Once published, the probe attaches INTID 332 through ArmCpu's `armcpu_spi_attach` (level), as sheng's GpuPowerProbe does. GICD showed it enabled, group 0, priority 0xa0, routed to CPU 0.
  - The handler reads `RBBM_INT_0_STATUS`, clears it through `RBBM_INT_CLEAR_CMD`, and calls `native_adreno_gpu_interrupt`. A storm (100000 interrupts in a row with nothing to clear) masks `RBBM_INT_0_MASK`.
  - In `m4-gpu53` the two rounds took 2 interrupts, both with `CACHE_FLUSH_TS` (0x100000). The driver ran 2 completion passes, and one waiter slept and was woken by a pass (no deadline or periodic wakes). Both rounds were 4 of 4.
- **The GPU registers stay mapped after a publish.** Before this, the probe released them after the rounds, while the published accelerator's ring, timer and now its interrupt still used them.

**G3c step 2: the Metal plugin and Turnip in backboardd** (`m4-gpu54`..`61`, card entry `xnu-gpu`). The plugin loads, its raw userspace test passes, and Turnip gets as far as its first submit. **The A630's CP then rejects an opcode in Turnip's command buffer.**
- **The userland, built on the Mac** (all output git-ignored, in `UniXNU/build` and `UniXNU/.cache`):
  - Setup as zeta's `scripts/ci-gpu-userland.sh`: Bison 3.8 and Flex from Homebrew, the `.cache/mesa-venv` venv (meson, mako, pyyaml, packaging, ply), Mesa at the pinned commit with UniXNU's 17 patches, and metal2vulkan at its pin. Rust 1.98.0 with `aarch64-apple-ios`.
  - **Flex:** `.cache/mesa-tools/bin/flex` points at macOS's `/usr/bin/flex` (2.6.4). Homebrew's 2.6.13 makes generated lexers define `_POSIX_C_SOURCE`, which hides Darwin's `Dl_info` and the endian macros.
  - **Chained fixups:** Xcode 27's linker drops them for an iOS dylib linked with `-undefined dynamic_lookup`, and `macho-self-bind-weak-imports.py` needs them. So `build/mesa-tu-ios` is configured with `-Wl,-fixup_chains` in `c_link_args`/`cpp_link_args`/`objc_link_args` (meson configure; the build script keeps it).
  - The commands: `build-turnip-darwin.py --target ios`, `build-adreno-metal-plugin.py --no-replay` (the replay is recorded on the A740 simulation), `make-owner-trust-bundle.py` (with `os-root.trustcache` copied to `build/original-static-system-trust/original-static-system.bundle`, the same SHA `7416ca4f`), and `make-gpu-addon.py --no-daemon build/s9-gpu-addon.bin`. The daemon is left out because its addon also replaces the system's `bluetoothd` and `iomfb_fdr_loader` jobs.
  - Payload: `./unixnu build payload --owner-trust-cache build/adreno-metal-plugin/owner-trust.bundle --gpu-addon build/s9-gpu-addon.bin --data-ramdisk ../unixnu-s9plus/out/data/data-1g.img -D ../unixnu-s9plus/UniXNU-star2qlte`. The owner bundle holds the plugin's, the daemon's and Turnip's CDHashes before the two Apple modules unchanged, so other entries boot as before. `card.sh` now also stages `kernel.macho.gpuaddon`.
- **The board's side:**
  - `Sdm845UfsProbe.cpp`'s `native_ram_block_gpu_addon` is RamBlock's real handover now (`/chosen/memory-map/GpuAddon`), not a stub.
  - **The accelerator Metal finds:** IOServiceMatching("IOAcceleratorES") never saw the published `NativeAdrenoGpu` (`m4-gpu55`: backboardd ran and read nothing from it). `build-sdm845-ufs-probe.py` now builds the staged `AGXAccelerator` (`NativeAdrenoAccelerator.cpp`), as UniXNU's `build-adreno740-accelerator.py` does. Its initializer leaves `__mod_init_func`, and the base's constructor, destructor and metaclass are bound to the addresses UniXNU audited in the 21H461 kernelcache. This board's prelink puts them at the same addresses: all four entry points' SHA-256s match.
  - `Sdm845GpuProbe.cpp`'s `publishMetal` (sheng's, run from the `metalMonitor` thread at `s9gpumetal=1`) loads IOGPUFamily, registers the class, and puts `MetalPluginName`, `MetalPluginClassName` and `NativeSandboxGrantProcess=backboardd` on it. `m4-gpu56` onward: stage 5 of 5.
  - `metalMonitor` logs the addon's install and mounts, the plugin's opens, markers and reports, and every 10 s (every 0.5 s while markers move) the CP, interrupt, fence-wait and SMMU state.
  - `xnu-gpu` is `xnu-data` plus `s9gpumetal=1 gpu-addon=1 s9gpustop=0`. Without `s9gpustop=0` the probe ends the run 10 s into launchd, before backboardd starts (`m4-gpu54`).
- **What runs:**
  - The addon's 5 files are in Data and mounted over `/System/Library/Extensions` (stage 5). The LaunchDaemons mount finds no source, as intended.
  - backboardd reads `MetalPluginName`, loads the plugin (the owner trust module passed AMFI) and opens the GPU under the sandbox grant.
  - The raw userspace test (`NativeAdrenoUserTest.h`) passes: "s34 e0 v4/4".
  - Turnip marks 6001..6008: library, entry points, instance, physical device (as GPU 630 from chip id 0x06030001), device, buffer memory mapped, command buffer recorded, submitted. It never reaches 6009 (fence signalled), and the plugin's watchdog reports "W 6008".
- **The CP error:** `RBBM_INT_0_STATUS` bit 9 (`CP_HW_ERROR`) with `CP_INTERRUPT_STATUS` 1 (OPCODE_ERROR). The ring's read and write pointers are equal (0x91), so the bad packet is inside Turnip's IB, not in the driver's A6XX framing. `CP_SQE_STAT_DATA` after `CP_SQE_STAT_ADDR` = 1 read 0 (`m4-gpu61`, `s9gpusqestat=1`). The SQE firmware is version 0x016ee18a, patch level 1 (patched, with `CP_WHERE_AM_I` by Linux's check).
- **What it took, run by run:**
  - **`m4-gpu56`:** panic in `task_restartable_ranges_synchronize`: a backboardd thread stayed on its core for over 655 ms. The probe's ring pause (`ringIdle`) now gives up the core (`IOSleep(1)`) when it can block.
  - **`m4-gpu57`:** `CP_HW_ERROR` stays asserted once the CP stops, and the level line fired 576,655 times on CPU 0. The handler now masks bits 9 and 23 after the first error, and masks any other non-fence status that repeats 1000 times in a row.
  - **`m4-gpu58`/`59`:** hard hangs (no panic, an empty DRAM log) with `CP_SQE_STAT` and `CP_IB1_*` read in the interrupt handler, also for `HANG_DETECT`. `m4-gpu60`, with only `CP_INTERRUPT_STATUS`, `CP_HW_FAULT` and the read pointer read there, ran all 480 s.
  - **`m4-gpu61`** (the SQE read only on an opcode error) also froze, ~5 s after the error. So the freezes after a CP error are intermittent, and probably downstream: the display waits on GPU fences now that the accelerator is published (`m4-gpu57` ended in a `NativeLegacyDisplay` panic). The owner saw a green bar on the screen in `m4-gpu59`.
- **The host simulation** (`check-turnip-darwin-host.py`, which could record Turnip's first submission with `FD_RD_DUMP`) doesn't build in this UniXNU checkout. It needed a stub `sys/resource_private.h` (put in `build/turnip-darwin-host/host-include/`), and then failed to link: `native_gpu_trace_record` is missing. Its chip id is also fixed at the A740's (`host_gpu_service.cpp`).

**Next: find the opcode.**
1. **Dump Turnip's IB from the kernel:** after a CP error, have the monitor thread (not the interrupt) look up the last submission's buffers in `NativeAdrenoSubmit` and log the PM4 headers of its IBs. Then compare the type-7 opcodes with `adreno_pm4.xml`'s A6XX set.
2. **Or fix the host simulation** in a scratch copy (link `NativeGpuTrace`, chip id 0x06030001, A630 GMEM and UBWC info), record with `FD_RD_DUMP`, and decode with Mesa's `cffdump`.
3. **Likely suspects** are packets Turnip only emits for some A6XX generations, or firmware-gated ones. Mesa's `freedreno_devices.py` A630 entry says which features Turnip assumes.
4. **A recovery path:** a6xx_recover's reset and hw_init through `native_adreno_set_restart`, so a bad job doesn't leave the CP halted and the display waiting.

**The IB dump (2026-11-14, `m4-gpu62`, `m4-gpu63`), built but not seen yet:**
- **Driver side:** `package/NativeAdreno-peek-job.patch` adds `native_adreno_job_ibs` (the oldest active job's fence and its IB addresses and sizes, from the job's ring words) and `native_adreno_peek_job` (words at an address through that job's address space). Both are tried under the driver's lock and never wait on it.
- **Board side:** `dumpIbs` in `Sdm845GpuProbe.cpp` runs once from `metalMonitor` after `gCpErr` is set.
  - It logs each IB1, then the IB2s and draw-state groups they name (0x3f, 0x37, 0x57, 0x43), up to 3072 words: `s9gpu: ibdump <n> <iova> <dwords>`, then `s9gpu: ibw <n> <index> <16 words>`.
  - The CP's IB1 and IB2 registers come last.
- **Mac side:** `scripts/decode-ib-dump.py <xnu log>` walks the packets with names from Mesa's `adreno_pm4.xml` and `a6xx.xml`. It lists every type-7 opcode with no A6XX variant (for example `CP_THREAD_CONTROL`, A7XX-only) and every bad header as a suspect.
- **`m4-gpu62`:**
  - The raw test passed (s34 e0 v4/4) and Turnip reached 6008.
  - The CP error was logged (OPCODE_ERROR, rptr == wptr 0x91), then nothing more: not even a line before the dump's first step.
  - The watchdog reset the phone.
- **`m4-gpu63`** (with a flushed line before each step of the dump) hung the same way at about 80 s of uptime, before backboardd had loaded the plugin (markers 0). So the hang isn't the dump, and isn't Turnip's commands.
- **The hang:**
  - `m4-gpu58`, `59`, `61`, `62` and `63` all stopped feeding the watchdog at 60 to 90 s of uptime; only `m4-gpu60` lasted 535 s.
  - `m4-gpu55` and `m4-gpu57` also lasted (362 and 513 s), and 57 had CPU 0 held by the interrupt storm the whole time.
  - It's a hard hang: the watchdog thread itself stops. It comes around the time backboardd starts, with or without GPU work.
  - The log is copied to UFS every 5 s and on every monitor flush, so the hang could also be a UFS write that never completes.

**The hang bisect (2026-11-14, `m4-gpu64`..`m4-gpu74`).** The new card entries are `xnu-gpu-nometal`, `xnu-gpu-noirq` and `xnu-gpu-noaddon`.

| Run | Entry | Result |
|---|---|---|
| 64 | Metal off | Full run (397 s) |
| 65 | Interrupt off | Full run (480 s), but the raw test stopped at s11 (fence timeout), so less GPU work |
| 66 | xnu-gpu | Hung at 86 s, markers 0, interrupt count steady at 2 (no storm) |
| 67 | Interrupt off | Raw test passed (polled), Turnip reached 6008, hung at 81 s: **not the interrupt** |
| 68 | Metal on, no addon (no plugin bundle) | Full run (407 s) |
| 69, 70, 72 | xnu-gpu | Full runs, each with the CP error |
| 71 | xnu-gpu | Hung at 88 s (the run was cut off; the log was read by hand afterwards) |
| 73 | xnu-gpu | Panic in SpringBoard at 165 s, then ran on to 513 s |
| 74 | xnu-gpu + VBIF drain | Raw test v3/4, no Turnip, no CP error; hung at about 345 s |

- **What the hang needs:** the plugin bundle loaded by Metal clients. It happens without Turnip, without the interrupt, and as late as 345 s.
- **What m4-gpu73 caught:** the panic was `task_restartable_ranges_synchronize`'s 655 ms `hw_wait_while_equals32` timeout (`locks.c:607`, symbolicated against `kernel.macho`). It's the same panic as `m4-gpu56`: a thread of SpringBoard sat on a core in the kernel that long. SpringBoard's method 7 was in flight, status `kIOReturnTimeout`. The core PCs in the panic log are 0, so the thread holding the core isn't known.
- **The stall handler isn't it:**
  - Its `drainBus` writes `GBIF_HALT` (0x3c45) and spins 2 x 20000 reads, but the A630 has a VBIF, not a GBIF. `package/NativeAdreno-a630-vbif-drain.patch` now does what Linux does for a GPU without a GBIF: `VBIF_XIN_HALT_CTRL0/1`, with at most 2000 reads.
  - But in `m4-gpu74` the handler never kicked or drained (the new "stall handler" line: 0 and 0). The patch is right for the A630 and not yet exercised.
- **The raw test is also intermittent:** v3/4 (one of the four values wrong) in `m4-gpu73` and `74`, then 4/4 from SpringBoard later in 73.

**Which thread holds a core (`m4-gpu75`, `m4-gpu76`, `s9stuck=<ms>`, default 200):**
- **How it works:**
  - `patch-armcpu-sdm845.py` adds a tick hook, `armcpu_tick_hook(core, fromIdle)`, which ArmCpu calls on every timer interrupt.
  - `Sdm845GpuProbe.cpp`'s `stuckTick` reads the interrupted state, `cpu_int_state` (thread + 0x1d0, then + 0xc0, the offsets `ml_at_interrupt_context` uses in this kernel).
  - A thread interrupted in the kernel on the same core past the threshold is logged by `stuckMonitor` as `s9stuck: #n cpu pid thread ... in the kernel for N ms at M MHz: pc lr sp cpsr; frames ...` (M, since `stuck1`, is the core's cluster step from `Sdm845Thermal.cpp`, 0 with `s9therm=0`). Symbolicate with `atos -o kernel.macho -arch arm64e`; addresses at 0xfffffff004…/005… are in prelinked kexts and don't resolve.
- **`m4-gpu75`:** every report was an idle thread (`machine_idle`, `machine_track_platform_idle` from `processor_idle`). Flushing every 50 ms also copied the log 3220 times. Idle PCs are now excluded, and the monitor flushes at most once a second.
- **`m4-gpu76`** ran 536 s. It logged 39 reports, but the ring lost 90 KB, and one survived: launchd (pid 1) in `Sdm845UfsBlock::doAsyncReadWrite` → `IOMemoryDescriptor::readBytes` → `copypv` → `flush_dcache` for 200 ms (`Sdm845UfsProbe.cpp:1793`). That's a long UFS read's cache flush on the CPU, not a hang.
- **The display panic is the GPU hang reaching the screen:**
  - At 80 s, the CP error.
  - At 83 s, IOMFB logged "swap_wait_gated: CommandWake didn't happen even after 5 seconds … cancelling swaps".
  - Then a panic: `NativeLegacyDisplay: leaf=345 caller=fffffff00578c1cc stage=10`. That's `native_legacy_backend_guard` (`LegacyDisplayProbe.cpp:496`): the swap cancel calls display backend leaf 345, which the legacy display doesn't implement.
- **A panic doesn't end the run here:** the log runs on after the panic in both `m4-gpu73` and `m4-gpu76`. So only the panicking core stops. If it holds locks the rest needs, the system seizes up later, and whether the panic text reaches UFS first is luck. **The "hard hangs" are probably such panics.**
- **Next:**
  1. **Flush the log on a panic.** `PE_panic_hook` is a plain function in this kernel, so this needs an XNU patch to call the board's flush. The UFS driver polls (`s9ufsspin=1`), so the flush may work in panic context.
  2. **Stop the display waiting on a stopped GPU: done.** See "The display after a CP error" below.
  3. **Implement or no-op leaf 345** so a swap cancel doesn't panic.
  4. **A GPU recovery path** (`native_adreno_set_restart`).

**The display after a CP error (`m4-gpu77`..`m4-gpu80`):**
- **The fix:**
  - `package/NativeAdreno-zz-gpu-stopped.patch` adds `native_adreno_gpu_stopped`. Once it's set, `native_adreno_fences_detail` answers without the lock, with submitted and retired both the newest submitted value it has already handed out. Every target the display captured then counts as passed (`detail[2]` 5).
  - `gpuIrq` sets it on the first CP error; `s9gpustopped=0` leaves it off.
- **Result:**
  - In `m4-gpu77` the CP error came at about 58 s. By 110 s the display had 11 swaps, 11 retired and 0 held for the GPU ("display:" line). There was no IOMFB "CommandWake" message and no leaf-345 panic.
  - Runs 77 to 80 all reached their planned end; the watchdog stopped "as the test asked".

**The opcode error is an empty IB (`m4-gpu77`, `m4-gpu80`):**
- **What the dump found:** the job the CP stopped on (fence 10) is one IB of 12 dwords at 0x100000000, with the CP's IB1 at 0x100000000 and 0 remaining. All 12 words are 0 in DRAM. A zero isn't an A6XX packet header (type 0), so the CP stops with OPCODE_ERROR.
- **Not a CPU cache:** `m4-gpu80` read the same words through the kernel's cacheable physical map too (`ml_phys_read_word`, the `ibc` lines). They're 0 there as well, at 238 s and again at 298 s.
- **So the pages behind the GPU's mapping hold nothing:** Turnip's command words went to other pages, or the memory was replaced after it was filled. The write-combine audit didn't run (0/0/0/0), and the coherence sample was never taken (needs `diag=1`).
- **`m4-gpu72`** found a different job (166 dwords at 0x100027000); its words weren't read.
- **The page check (`m4-gpu81`, `package/NativeAdreno-zz-page-check.patch`):**
  - **What it does:** `native_adreno_page_check(fence, iova)` gives, for a job's IB address, the BO token, the physical page from the driver's spans and from the view descriptor, the client's user address and the physical page its own pmap gives (`pmap_find_phys`), the word there, and the GPU leaf descriptor (`leafPhysical`).
  - **How it finds the connection:** the patch keeps a table of live connections (`gPageConns`) and a `tokenAt` accessor on the core. `dumpIbs` logs it as `s9gpu: ibpage`.
  - **Result:** the IB (fence 11, 166 dwords at 0x100027000, the start of BO token 5, a system BO viewed through its own descriptor: flags 0xb; client pid 57) gives the same page everywhere. Spans 0x15a0f8000, view 0x15a0f8000, and the client's user address 0x103493000 → 0x15a0f8000. The word the client's own page holds there is 0 too (at 170, 230 and 290 s).
  - `leafPhysical` found no leaf for 0x100027000 (0), so the GPU table's page isn't confirmed yet. It may only walk the kernel VM's regions.
  - **So the kernel's mappings agree.** The client's own view of the IB holds zeros, so the command words never reached this BO (or were cleared after). The cause is on the owner side: which BO or address Turnip's command stream writes into, against the address it submits.
- **Turnip's own view at submit (`m4-gpu82`/`83`, `package/mesa-tu-ib-trace.diff`, `package/NativeAdreno-zz-tu-trace.patch`):**
  - **What it does:** `darwin_submit_add_entries` (Mesa's `tu_knl_darwin.cc`) sends a note of kind 9 for the process's first 12 IBs: GPU address, bytes, handle, CPU-map token, `bo->map + offset`, and the first 16 words read through that pointer. The kernel keeps them in `native_adreno_tu_trace`, and the board logs them as `s9gpu: tu ib`.
  - **Result (`m4-gpu83`):** IB #0 is gpu 0x100027000, 664 bytes, handle 5, token 5, cpu 0x1006fc000, offset 0 of a 0x4000 BO. All 16 words are 0 **through Turnip's own pointer, at submit time.** The page check maps that user address to the same page as the spans and the view (0x15d45b000), and the word there is 0.
  - **So no kernel view is wrong.** Turnip's own mapping of the BO holds zeros at the moment it submits. Either the command stream wrote through another pointer, or the writes never stayed in the write-combined user mapping.
  - **The raw test** (`NativeAdrenoUserTest.h`) fails the same way, in its write-combined pass (map flags 0x401, step 28): 12 dwords of CP_MEM_WRITE at 0x100000000 read back as zeros on the GPU's side.
- **Where Turnip's words go (`m4-gpu84`):**
  - **The new rows:** `tu_cs.cc` sends two more kinds. `tu cs bo` comes from `tu_cs_add_bo`: it writes a magic to the BO's last word and reads it straight back. `tu cs entry` comes from `tu_cs_add_entry`: the entry's pointer against `bo->map`, its first 16 words, how many words are non-zero, and the BO's last word. The submit row adds the BO's last word (`last`). The kernel ring is now 64 rows.
  - **A fresh BO holds stale data in DRAM:** handle 3's first words were ARM64 code (910243e9 …), and handle 5's last word was 0x3a7478 before the magic.
  - **The pointer is right:** the entry's pointer equals `bo->map`, and the magic read straight back.
  - **Whole lines vanish afterwards:** by `tu_cs_add_entry` the magic was gone (0). Only 87 of the IB's 166 words were non-zero, even in Turnip's own view. The dump shows exactly which: words 32-63 and 96-111 are zero, which is whole 64-byte lines. The rest is a valid `tu6_init_hw` stream (CP_EVENT_WRITE, SP_UPDATE_CNTL, …, CP_MEM_WRITE). The CP stops at word 33, the first zero.
  - **Cause:** the kernel zero-fills a pageable BO through the cacheable physical aperture, leaving dirty zero lines in the CPU cache, while DRAM keeps its old contents. Turnip then writes through the uncached (write-combined) view straight to DRAM, and whenever one of those dirty lines is evicted it overwrites 64 bytes of the IB. `m4-gpu83` lost every line; `84` lost some.
  - **Why the driver missed it:** `NativeAdrenoMemory::prepareSystem`/`allocateSystem` clean a default-attribute BO after the zero fill but skip write-combined ones (`if(!write_combined)`).
- **The fix (`package/NativeAdreno-wc-zero-fill.patch`):** write-combined system BOs are cleaned and invalidated by physical runs too, so no aperture line outlives the fill.
- **It holds (`m4-gpu85`):**
  - No CP error, fault or hang all run. SpringBoard's Turnip ran 830 GPU interrupts with every fence retired (830/830), then went idle (inflight 0 at 97 s).
  - Every `tu cs entry` (24 of them, across handles 18-31) is a full stream: `tu6_init_hw` and render passes. The run reached its planned end (the watchdog stopped at 317 s as asked).
- **The "black frames" were the probe, not the GPU (`m4-gpu86`):**
  - **Why they read black:** with direct scanout (`dpu-scanout=2`, since `m4-dpu2`) the panel shows what VIG0 fetches. The `s9fb: sample` line still read the GOP boot buffer, which nothing draws into then. Every direct-scanout run read 0/1152 lit, with or without Metal.
  - **The new sampler:** `s9fb: N s: scanout <iova> ystride …` samples the same 48 x 24 grid from VIG0's source address and stride. It goes through `native_ufs_dpu_translate` (new in `Sdm845UfsProbe.cpp`: the display window's level 3 tables) and `ml_phys_read_word`.
  - **Result:** at 180 and 240 s the panel scanned the compositor's own surface (0x14000000/0x16000000, stride 0x1700). It is CPU-composited, not GPU: see `m4-gpu88`. It was 241/1152 lit: black x911, white x199, 666666, 1ac1fb. That's the same picture as the CPU-rendered `m4-touch9` (241 lit, black x911, white x197). It is the home screen after the Home unlock, not the lock screen (see `m4-gpu88` below).
  - At 120 and 300 s the display had flipped back to the boot buffer (`s9direct` "back" 1 → 2), and that reads black.
- **The flips back are display sleep, which is correct (`m4-gpu87`):**
  - **What it is:** every flip back is a *blank swap*, a request with no surface ("all layers disabled over black"). `kickOnce` fills the GOP buffer black and calls `directToBoot`, so the panel scans the black boot buffer. IOMFB's `request_power_change … powerstate0` follows within the same few log lines each time. That's backboardd turning the display off on the idle lock screen.
  - **The wake:** a later `powerstate1` is followed by new surface swaps, and VIG0 flips straight back to the composited surface (`m4-gpu86` and `m4-gpu87` both show 241/1152 lit at 180/240 s).
  - **The timeline in `m4-gpu87`:**
    - 118.35 s (mach uptime; the probe's own clock reads ~90 s): blank swap, then `powerstate0`.
    - Later: `powerstate1` (the first auto Home press), and the composited home screen is up by the probe's 180 s line.
    - 315.07 s: blank swap again (swap 29), then `powerstate0`.
    - The per-reason counts end at blank 2 and every other reason 0. No copy fallback, CP error or panic.
  - **The instrumentation, in UniXNU directly** (`drivers/GopFramebuffer/NativeLegacyDisplay.cpp`; it is generic, not a board workaround):
    - `directToBoot(reason)` counts each flip back in `native_legacy_direct_back[6]`: blank, half float, GPU bypass, no slot, stop, still latching.
    - It also calls an optional hook, `native_legacy_direct_back_observed(reason, slot, iova, power)`. `power` is the last `setPowerState` ordinal.
    - The board side, `LegacyDisplayProbe.cpp`, logs each one as `s9direct: back at T s: <reason> (slot, iova, power, swaps)`, and adds `s9direct: N s: back: blank … latching …` to the 60 s report.
    - "latching" splits out a swap that arrived while a flip was still latching. It used to fall through to `directToBoot` as well.
  - **Nothing to fix in the swap path.** The CPU-copy path shows the same black, by filling the GOP buffer. `power` stays 1 throughout, because the family's display power request never reaches `setPowerState`. The panel (S6E3HA8, AMOLED, command mode) has no backlight, so the black frame already lights nothing. A real panel off (DCS display off / sleep in on `powerstate0`, sleep out / display on on `powerstate1`) would need a DSI command path, which UniXNU doesn't have: command DMA from a buffer mapped through the display window.
- **The home screen reaches the panel through direct scanout, composited on the CPU (`m4-gpu88`):**
  - **The new grid:** the scanout sampler now also prints its 48 x 24 grid (`s9fb: N s: scanout row NN …`) whenever the picture changed since the last one it printed.
  - **What it shows:** after the entry's 8 auto Home presses (`offline-hid-auto-home=40`), VIG0's surface at 180 s is row for row the CPU path's home screen. It matches `m4-touch9` frame 49, and `m3-cpu1` frame 15 (115 s, right after the unlock): oversized iPad Pro icons and the dock at rows 44-46.
  - **Which numbers mean what:** the lock screen is ~120/1152 lit (`m3-cpu1` frame 10: a small clock); the home screen is 235-241.
  - **The rest of the run:** no CP error, no panic, nothing held for the GPU. The latch mean is 14.9 ms and the longest 31.7 ms. Display sleep follows at 322 s (blank swap, `powerstate0`).
  - **Slower than the copy path:**
    - Between the probe's 120 and 180 s lines, the CPU path (`m4-touch9`) presented 30 swaps; the GPU path presented 16 flips.
    - By the end the GPU run had 31 swaps against 51.
    - Metal's fence waits: 732 waits, 4.1 s in all, the longest 197 ms.
    - Correction: `m4-touch9` had a real finger on it, so it isn't a fair baseline. Against `m4-dpu3` (direct scanout, no Metal), the unlock is 12 swaps in both, at the same 65-270 ms intervals.
- **The GPU is not in the frame path (`m4-gpu85`..`88`):**
  - **When the GPU works:** all GPU work is one burst at the probe's ~82-94 s. It is SpringBoard's Turnip (15 opens, 14 closes, last opener SpringBoard). Then it stops for good: the interrupt count (761 in `m4-gpu88`), the fence waits (732) and CP rptr/wptr (0x1195) don't move again.
  - **Meanwhile the display keeps going:** it goes from 11 to 31 swaps, through the wake, the unlock and the home screen. So backboardd's render server composites on the CPU, and direct scanout shows that CPU-composited surface. HANDOFF's earlier "GPU-composited" wording was wrong.
  - **What that explains:** the frame rate is the CPU compositor's, the same as `m4-dpu3` without Metal (about 8-10 swaps a second through the unlock).
  - **What's next is G4** (Metal composition into the direct-scanout surfaces): find out why the render server doesn't use the Metal device, or how it falls back.
  - **`P2 ee00002d8`** is the plugin's own frame-copy helper (`NativeMetalBridgePhase.h` `serveScanout`): `NGP_METHOD_MODE` answers `kIOReturnNotReady`. That's expected with direct scanout, and it's not the compositor.
  - **The swap timeline's "offer" column was shifted:** blank swaps never got stage 1, and the timeline pairs each offer with the oldest swap not offered yet. Lined up again, a swap flips within a few ms of its submit. `NativeLegacyDisplay.cpp` now calls `native_legacy_swap_stage(1)` on a blank swap. That builds, but no run has had it yet.
- **G4 first light: the render server on Metal (`m4-gpu89`, `m4-gpu90`, card entry `xnu-gpu-metal`):**
  - **Why it never happened before:**
    - The plugin hands Metal a device only when `NativeAdrenoMetal.publish` sits next to its bundle (`NativeAdrenoMetalPlugin.mm`, `publish::requested()`). Our addon was built without `--publish`.
    - So `-initWithAcceleratorPort:` ran the self-tests and returned nil, and QuartzCore composited on the CPU.
  - **The switch:**
    - The addon's files stay in the kept Data volume once written, and nothing deletes them. So a `--publish` addon would make every later `xnu-gpu` boot publish.
    - Instead the plugin now also takes `metal-publish=1`, and `metal-publish=0` forces the tests even with the file (UniXNU `drivers/AdrenoMetal`, uncommitted).
    - The plugin, the owner trust bundle and `build/s9-gpu-addon.bin` are rebuilt. The self-test build is kept in `UniXNU/build/g3-selftest-backup/`.
    - The new entry is `xnu-gpu-metal` = `xnu-gpu` + `metal-publish=1`.
  - **`m4-gpu89`:**
    - backboardd (pid 57) submits Turnip streams, and the panel shows the GPU-rendered lock screen. The 300 s grid is the small clock and date, plus "Press home to open" at the bottom.
    - Swaps come every 23-48 ms (about 30 a second, against 8-10 on the CPU), and each flips about 20 ms after its submit. 830 flips by 300 s.
  - **The hang, in both runs:**
    - **What fires:** `RBBM_INT_0` bit 23 is HANG_DETECT, not a CP opcode error. The probe's "CP error (status 0x800000)" means the GPU's hang detector fired.
    - **What's stuck:** RBBM_STATUS 0xee1005 is HLSQ, SP, TPL1, UCHE and PC_DCALL busy with CP rptr == wptr. The CP has fetched the whole job, and shader work never finishes.
    - **When:** after about 700 frames in `m4-gpu89` (dump at 277 s), and about 70 in `m4-gpu90`.
    - **The job is the same both times:** fence 901/506, 5 IBs at 0x104535000 (330 dw), 0x10450f000, 0x10452f000, 0x10452b000 and 0x104539000 (153 dw, ends in `CP_WAIT_MEM_WRITES`).
    - **What's in the job:** IB 0 holds `CP_BLIT`s. IB 2 calls three sub-IBs (state at 0x100009f80, 0x104533140 and 0x10000a200), then `CP_EXEC_CS` 12x6x1. So a compute dispatch, probably a blur or backdrop pass, hangs the A630.
    - **What happens after:** `native_adreno_gpu_stopped` is set, the display stops waiting, and swaps stop (70 → 73). Nothing resets or restarts the GPU yet.
  - **The log:** with the compositor on the GPU, the Turnip command-stream rows filled the ring. They're now opt-in (`s9tutrace=1`, `Sdm845GpuProbe.cpp`). After the hang, the IB dump and its five redumps are most of what's left.
  - **Next:**
    1. Find the compute shader: its program address and constants from IB 2's state, the binary through `dumpRead32`, and `ir3` disassembly. Look for what A630 can't do that A740 can: the shared-memory size, the thread size, `SP_CS_*` config.
    2. A GPU recovery path (as msm's `a6xx_recover`: reset, re-init and restart the CP, then retire the hung job as failed), so one bad job costs a frame instead of the display.
- **GPU recovery works (`m4-gpu91`, `m4-gpu92`):**
  - **What was missing:** the driver already has msm's recovery. `nativeAdrenoHangcheck` checks every 500 ms; `NativeAdrenoSubmit::recover` retires the hung job as failed and replays the rest. It only needed the board's restart hook (`native_adreno_set_restart`), which this board never installed: hangs were counted ("recovery hangs 461 restarts 0") and the display froze.
  - **`gpuRestart`** (`Sdm845GpuProbe.cpp`) is `a6xx_recover` for a GPU whose GMU it doesn't power-cycle, as sheng's:
    1. halt the SQE (`CP_SQE_CNTL` 3);
    2. drain the VBIF (`VBIF_XIN_HALT_CTRL0/1`);
    3. hold `RBBM_SW_RESET_CMD` (0x43) for 100 us;
    4. run `a630HwInit` again (the hw_init register block, moved out of `gpuCp` so both can call it);
    5. `NativeAdrenoRing::restart`, the SQE started, then `CP_ME_INIT` and `CP_SET_SECURE_MODE 0`, unfenced so the replay keeps its fence numbers;
    6. wait for the CP to go idle;
    7. clear the probe's first-error state and `native_adreno_gpu_stopped`, so the display waits for fences again and the next hang is caught.
    - `s9gpurecover=0` leaves the hook out. Each restart logs `s9gpu: metal N s: restart …`.
  - **A deliberate hang:** `s9gpuhangtest=<s>` submits, that long after publication, a job through its own user client: `CP_WAIT_REG_MEM` for a value that's never written, then a `CP_MEM_WRITE`. Card entry `xnu-gpu-metal-hang` (120 s).
  - **`m4-gpu92`:** three restarts, all successful, each reset leaving RBBM status 0x1.
    - Probe 100 s: a real hang at fence 507.
    - 120 s: the test job, fence 509. Its waiter returned 0, and the target was untouched, so the job never ran past its wait. 4 of 4 checks.
    - 150 s: a real hang at fence 520.
  - **After the restarts:** the ring keeps moving (rptr == wptr 0x2ae, then 0x92 and 0xbc, RBBM idle) and fences retire. The GPU-drawn home screen is on the panel at 180/240 s, and display sleep follows at 300 s. No panic.
  - **`m4-gpu91`** (no test) had no hang at all. It unlocked to the GPU-drawn home screen.
  - **What's still slow:** frames wait for the GPU: in `m4-gpu92`, 22 waits of up to 983 ms, 17 of them over 250 ms. And the real compositor hangs (fences ~506-520 in three runs) still happen; recovery only limits the damage.
- **The compute hang, narrowed (`m4-gpu93`..`m4-gpu100`, 2026-11-15; not fixed):**
  - **Where:** always the same CoreAnimation compute job, CP parked on `CP_EXEC_CS` 12×6×1 (local 32×32). Fence 507 in `m4-gpu96`, `98` and `100`, 506 in `99`, 326 and 417 in earlier builds. RBBM status 0xee1005 (HLSQ, SP, TPL1, UCHE busy), no SMMU fault (cb1 FSR 0x400 is only the format field), no CP error in some runs (`m4-gpu95`: int0 0).
  - **New dumps** (`dumpIbs`, `Sdm845GpuProbe.cpp`): the hung job's compute shader (`s9gpu: shdump`/`shw`, from `SP_CS_OBJ_START`/`SP_CS_INSTR_SIZE`, which Turnip writes through `CP_CONTEXT_REG_BUNCH`) and its bindless descriptor set 0 (`s9gpu: dsdump`/`dsw`, DRAM against the cacheable map). The dump now also starts on the hangcheck's own count when there's no CP error and no restart. Card entry `xnu-gpu-metal-norecover` (`s9gpurecover=0`) keeps the hang in place for them.
  - **The shader** (disassembled on the Mac with Mesa's isaspec decoder, built by hand from `.cache/mesa-work`): a preamble that loads uniforms, three loops of 2D `isam` reads from two textures, then four `stib` writes. **No barrier,** and every loop ends (the outer one counts in 16 bits to a 16-bit uniform). The shader and all four dumps are identical, and the descriptors are identical in DRAM and the cache. t#2 is a 1440×2960 BGRA8 linear texture, t#4 12×64 RGBA32F, image 3 is 1440×370 RGBA16F in TILE6_3.
  - **Ruled out:**
    - **Register occupancy:** 24 vec4 regs at 1024 threads is over what an A630 SP holds (freedreno's `fd6_get_compute_state_info` caps that kernel at 512 threads; ir3's RA limits registers only when there's a barrier). An ir3 patch that applies the limit to every fixed-size compute shader gave 12 regs, THREAD128 and heavy spilling (`m4-gpu98`): it still hung. Reverted (the patch is not in `patches/mesa`).
    - **Workgroup size:** `metal-cs-max=512` (new, plugin: caps `maxTotalThreadsPerThreadgroup`, card entry `xnu-gpu-metal-cs512`): CoreAnimation went to 32×16 (12×12 groups), 24 regs, and it still hung (`m4-gpu99`).
    - **The driver's stall handler:** its stages are the A740's: a write-pointer kick with a TLB drop 50 ms into any job the CP doesn't advance on (a compute job never does), then a **GBIF** halt (0x3c45; the A630 has a VBIF, not a GBIF). `s9gpustall=0` (new: `native_adreno_stall_stages_off`, card entry `xnu-gpu-metal-nostall`) took no kick and no drain, and it still hung (`m4-gpu100`). The GBIF write on an A630 is still wrong and worth a board check.
  - **Next:** read the SP/HLSQ state at the hang (a6xx crashdump debug bus, as msm's `a6xx_gpu_state`) to see whether waves are stuck on a texture fetch or never launched; run the same shader alone through the plugin's user-client test to make it reproducible without SpringBoard.
  - **Mesa tree:** the tu IB trace (`package/mesa-tu-ib-trace.diff`) was taken out of `.cache/mesa-work` (`tu_cs.cc`, `tu_knl_darwin.cc`), because `build-turnip-darwin.py` refuses unrecorded changes. Turnip is now built only from the recorded patches.
- **The compute hang's SP state (`m4-gpu101`..`m4-gpu110`, 2026-11-15):**
  - **Counters** (`s9gpuperf=1`, the default: SP, TP, UCHE and HLSQ countables from `a6xx_perfcntrs.xml`, deltas every 10 s as "s9gpu: perf …"; at a restart, before the reset, the deltas since the last line ("9000+n s"), the same 200 ms later ("9100+n s"), then re-programmed after the reset).
  - **At the hang** (`m4-gpu109`, `110`, three restarts): 8 wave contexts resident, every SP busy cycle `long_sync` (waiting on a long-latency result), no ALU, no fetch, no instruction. TP busy, all of it `starve_uche`. UCHE busy with no read request, no VBIF read beat, no VBIF latency sample. HLSQ busy, launching nothing. **A UCHE read that never comes back from the bus,** with no SMMU fault.
  - **Before the hang** the kernel had run 104.6–104.9 M of its 128.5 M CS instructions and 72736–73248 of its 73728 invocations. The stop point repeats: 106.8 M twice in `m4-gpu106`/`107`, ~70.5–71.1 M in `105`/`108`. A clean run (`101`–`104`) runs it to 128,518,620 twice.
  - **Not the cause:** the counters (`m4-gpu103`, `s9gpuperf=0`, clean, like 101/102 with them: chance), the IB trace in Turnip (removed, still hangs: `105`–`110`), hardware clock gating (`s9gpuhwcg=0`, entry `xnu-gpu-metal-nohwcg`: 3 of 3 hung, `m4-gpu106`–`108`), display sleep (the restarts at 103–109 s come before the blank swaps at 119–128 s).
  - **The GPU clock: about 9.7 MHz.** SP busy counts 1.93 M cycles in the 200 ms `IODelay`, and TP's idle starve count is 4 × that per second (38.6 M/s). The kernel takes ~10.5 M SP cycles, about a second, which is the "frames wait up to a second for the GPU" item. After `GPU_SET` the board never sends msm's legacy DCVS vote (`GMU_DCVS_PERF_SETTING`, then OOB `DCVS_SET`), and its BW table has only the "off" level, with no interconnect vote for GPU to DDR. So the GPU runs at its boot clock, and its memory path relies on other masters' votes.
  - **Likely next:** vote a GX level through the GMU (`a6xx_gmu_set_freq`'s legacy path, perf index into the table already sent) and a DDR bandwidth level (a BW table with real levels, as KGSL does on sdm845, or an RPMh BCM vote for the GPU path), then see whether the hang and the 1 s frames both go.
  - **Fixed on the way:** the probe's 10 s status lines keyed on `s % 10 == 0` and vanished once the monitor's ticks drifted (`m4-gpu98`..`105`); they use their own clock now. The debug-bus dump (`dbgbusDump`, msm's register sequence) reads all zeros on this GPU: not working as programmed.
- **The GPU clock vote fixed the compute hang (`m4-gpu111`..`113`, 2026-11-15):**
  - **What:** after `GPU_SET` the board now runs `a6xx_gmu_set_freq`'s legacy path (`Sdm845GpuProbe.cpp`, end of the G1c HFI start): `GMU_DCVS_ACK_OPTION` 0, `GMU_DCVS_PERF_SETTING` (3 << 28) | level, `GMU_DCVS_BW_SETTING` 0xff, OOB `DCVS_SET` (set bit 23, ack 31, clear 31). In the probe's GMU window the DCVS registers are 0x23fc..0x23ff.
  - **`s9gpulevel=<1..7>`** picks the perf table's level (257 342 414 520 596 675 710 MHz). The default is 4 (520 MHz), and `s9gpulevel=0` leaves the clock alone. There's no devfreq, so the GPU stays at that level.
  - **Measured:** "s9gpu: G1c: DCVS level 4 (520 MHz) acked after 100 us, DCVS_RETURN 0". The core clock (CP counter 0, `ALWAYS_COUNT`, now logged as "s9gpu: perf clock") reads 519,999 kHz. TP's idle count went from 389 M to 21,056 M per 10 s (54×), so the old clock was about 9.6 MHz.
  - **The hang:** 3 of 3 runs clean (0 restarts; the CoreAnimation kernel runs to 128,518,620 instructions twice in each). With the same image and no vote, 6 of 6 hung (`m4-gpu105`..`110`).
  - **Frames:** the longest wait for the GPU went from 859 ms to 80–85 ms, none past 250 ms (5 before), and 38–44 frames held for the GPU by the end of the run, against 8.
  - **Temperatures** (`m4-gpu114`, new "s9gpu: temp N s" line every 10 s: TSENS0/1 read only, GPU top/bottom sensors 11/12, the hottest CPU, memory): the GPU at 39-43 C over 5 min, rising ~2 C; CPU max 55-59 C; memory 43-45 C; no hang (4 of 4 at 520 MHz). A light load: the display sleeps after ~2 min. Linux's sdm845 GPU trip is 95 C.
  - **The DDR bandwidth vote (`m4-gpu115`):** the GMU's BW table now has sdm845's GPU OPP bandwidths (0, 1.648, 2.724, 4.068, 6.22, 7.216 GB/s). The DCVS request names the bus level that matches the GPU level (520 MHz → 6.22 GB/s, index 4) instead of 0xff. Off with `s9gpubw=0`.
    - **cmd-db:** the probe now reads its 38 BCMs (address, unit, width, VCD). The A630 table's three DDR BCMs are `MC0` (0x50000: unit 2,000,000, width 16, bus width 4 from Linux's ebi node; votes 0x0ce0..0x3860), `SN7` (0x5005c) and `ACV` (0x5000c). SN7 and ACV keep their "off" words: their bus widths and ACV's enable bit aren't known for sdm845.
    - **Measured:** "DCVS level 4 (520 MHz), bus level 0x4, acked … DCVS_RETURN 0" and BW_TABLE ok. In the CoreAnimation kernel, SP UCHE stalls fell 22× (6.9 M → 0.32 M cycles) and long-sync waits 3×. The longest frame wait went from ~85 ms to 21 ms. The render server's first swap came ~15 s earlier, and the display slept by 60 s (87 s on its own clock). No hang.
    - **The cost:** nothing scales the bus down, so DDR stays at 6.22 GB/s even with the display off. Over 8 min: GPU 44-53 C (39-43 without), CPU up to 70.6 C (59), memory 48-55 C (43-45).
    - **Not checked:** the picture by eye.
  - **Load-following clock and bus (`m4-gpu116`):** a governor thread (`gpuGovernor`) runs devfreq's simple_ondemand, as msm does on the A630. Every 50 ms it reads the GMU's busy counter (`GMU_CX_GMU_POWER_COUNTER_XOCLK_0`, dwords 0x5044/5, at 19.2 MHz). At 90 % busy or more it jumps to the top level. Below that it takes the lowest level at or above the current clock × busy / 85 %. The bus level follows the GPU level (`kBwFor` {0,1,2,3,4,4,5,5}), and it votes only on a change, through `dcvsVote()` (shared with the start-up vote, under `gDcvsLock`). Boot arguments: `s9gpugov=0` (off), `s9gpugovms`, `s9gpuminlevel` / `s9gpumaxlevel` (1 / 7). It logs "s9gpu: gov N s: …" every 10 s, with the ms spent at each level.
    - **Measured:** 17 level changes, all acked. Over 306 s it spent 0.6 s above 257 MHz (0.25 s of it at 710). The busy share is ~0 % at idle.
    - **Temperatures are back to the unvoted run (`m4-gpu114`):** GPU 42-45 C, CPU max 57-59 C (65-68 C during boot), memory 45-47 C.
    - **Frames:** the longest wait for the GPU was 46 ms. That's between `m4-gpu114` (74-86 ms) and `m4-gpu115` (21 ms). 65 of 78 swaps were held for the GPU.
    - **The CoreAnimation compute kernel** (cs_instr=128518620) finished at ~120 s, against 59 s with the fixed 520 MHz vote: it ran mostly at 257 MHz. Its work is bursty, so the 50 ms busy share stays under 90 %.
    - No hang, no restart.
  - **Boost on a fence wait (`m4-gpu117`):** the governor now ticks every 10 ms and watches `native_adreno_wait_outer[4]`, which the fence-wait path bumps whenever a CPU thread sleeps on a pending fence. When it moves, the governor votes the boost level at once (`s9gpuboost`, default 4 = 520 MHz; 0 off) and holds it for `s9gpuholdms` (100) ms before ondemand may lower it. Ondemand still decides every 50 ms. The log line adds "(N boosts)".
    - **Measured:** 37 changes (18 boosts), all acked. Over 307 s it spent 4.5 s at 520 MHz and the rest at 257 MHz.
    - **Frames:** the longest wait was 24 ms (21 ms at a fixed 520 MHz, 46 ms with ondemand alone), and 35 of 91 swaps were held for the GPU (65 of 78 before).
    - **The CoreAnimation kernel** finished by 67 s (59 s fixed, ~120 s ondemand alone).
    - **Temperatures stay at the unvoted run's:** GPU 42-45 C, CPU max ~58 C after boot, memory ~46.6 C.
    - No hang, no restart.
  - **The bandwidth vote, scoped:** the board has no RPMh driver (`porting.toml` reserves `package/QcomRpmh*`; none exist), so msm's CPU-side interconnect vote would need an apps-RSC TCS driver first. The other route is KGSL's on sdm845: the A630 GMU votes DDR itself, from a BW table with real levels and `GMU_DCVS_BW_SETTING`. The BCM vote values come from cmd-db's aux data for the three DDR BCMs the table already names (0x50000, 0x5005c, 0x5000c). `kits/AdrenoFirmware`'s `AdrenoHfiBuildBandwidth` does that arithmetic for A7xx.
- **Still open:**
  - G4: the compute hang is fixed by the GPU clock vote (above): 7 of 7 runs clean since (`m4-gpu111`-`117`).
  - **The "8-minute cold reset" is the card's own limits, not a fault (2026-11-16):**
    - **The cap:** `m4-gpu105`/`107`/`110`/`115` each log `s9wdog: stopped feeding after 480 s`, which is the entries' `s9wdog=480`. `wdogMain` stops feeding then, and the watchdog resets the phone about 20 s later.
    - **The ~300 s ends:** most runs end sooner, through `offline-hid-done=150` (150 s after the last automatic Home press, `HidInputProbe.cpp` → `native_wdog_stop_after`). `m4-gpu118` stopped that way at 292 s.
    - **The long entry:** `xnu-gpu-metal-long` is `xnu-gpu-metal` with `s9wdog=900 offline-hid-done=0`.
    - **`m4-gpu119`:** eight cores and G4 ran the full 900 s. No panic, no GPU hang or restart (581 interrupts, every fence retired), and the reset came at ~958 s. The panel was asleep at the end (the boot buffer). Longer runs only need a larger `s9wdog` and `WAIT=` for `timed-run.sh`; its default wait is 1800 s.
    - **Not explained:** `m3-linlog2` (`xnu-data1`) ending at ~293 s with `s9wdog=900` and no end line.
  - **The frame on the panel (`m4-gpu120`, `s9frame=150` on `xnu-gpu-metal`):**
    - **How:** `ufsFrameCapture` (`Sdm845UfsProbe.cpp`) writes every other pixel and row of the surface VIG0 fetches to block 3000 of the UFS log area. It runs at the first composited frame after `s9frame=<s>` seconds and logs both pipes' fetch registers. `ufs-log.sh frame <out.png>` reads it back as a PNG.
    - **The picture** (`out/logs/m4-gpu120.frame.png`, at 189 s) is the iPadOS home screen, cleanly composited: status bar, App Store and Settings, the dock, correct colours, no tearing.
    - **What's wrong is the content:** the widgets are blank white rounded boxes, the large one overlaps the two small ones, and there's no wallpaper (black). The clock says Nov 14.
    - **The scanout is right:** both pipes fetch 720 x 2960 from 0x14000000 with stride 0x1700, VIG1 from x = 720 (out x 720), the image is 1440 x 2960, and the format is 0x237ff, the same as the boot buffer's. So the panel shows this frame.
    - **Not crashes:** `WidgetRenderer_D`, `chronod` and `PosterBoard` started once each and never exited.
  - **Why the widgets are blank (`m4-gpu121`, 2026-11-18):**
    - **GPU grant widened:** every Metal client except backboardd was refused the GPU ("IOUC AGXDeviceUserClient failed MACF"): the wallpaper poster extensions, `WidgetRenderer_D`, `iconservicesagent` and `mediaserverd`. `Sdm845GpuProbe.cpp` now grants all of them (`NativeSandboxGrantProcess`; `s9gpugrant=<list>` overrides). `m4-gpu121` logged no refusals and no GPU hang, but the picture was unchanged.
    - **iOS's own log, read from the Mac:**
      - Copy the APFS container part of #32 with `adb exec-out dd … count=1020` (bs 4 MiB) and attach it read-only (`hdiutil attach -readonly -nomount -imagekey diskimage-class=CRawDiskImage`, `mount_apfs -o rdonly,nobrowse,noowners`).
      - Copy `db/diagnostics` and `db/uuidtext` into a `.logarchive`. macOS's `log` refuses such an archive, so read it with Mandiant's `unifiedlog_iterator` (built in `out/tools/macos-UnifiedLogs`, `--mode log-archive`, JSONL).
      - The copies are in `out/datavol/`. There are 128 boots; the last one is boot UUID B5046E7D….
    - **The cause:** `pkd` rejects every widget extension: "Ignoring mis-configured plugin at [/Applications/<App>.app/PlugIns/<X>.appex]: plug-ins outside containing apps must be in /System". So `chronod` discovers an empty set of extensions, and every reload fails with ChronoCoreErrorDomain 1 "Unknown extension process". `WidgetRenderer` then has no entry and no placeholder ("Keybag unlocked; … couldn't find one to show"), so the widgets draw blank.
    - **Behind it, the LaunchServices database:** across the boots `lsd` logged "Unable to create bundleRef" 1,691 times and "Failed to fetch app bundle unit: # for extension point" 250 times. The extension records point at app units that aren't there. The database is `/var/mobile/Containers/Data/InternalDaemon/8D9068FF-…/Library/Caches/com.apple.LaunchServices-5028-v2.csstore` (and a `SystemDataOnly-` twin); it's a cache that `lsd` rebuilds when it's missing.
    - **Also in the log:** "Failed to copy activation record" (MobileActivation, 915 times: the device isn't activated); SpringBoard's "CGContext…: invalid context" (hundreds of times); and CoreUI's "device subtype … and idiom pad … not a matching pair".
    - **Apple strips these format strings** out of the binaries; they live only in `uuidtext`. So PlugInKit's rule can't be found by searching strings in the shared cache.
    - **A fresh LaunchServices database didn't help (`m4-gpu122`, 2026-11-19):**
      - **The change:** I removed both csstore files on an APFS clone of the Data copy, then wrote only the 290 changed 4 KiB blocks (29 runs) back to #32. The phone was checked to hold the original at each run beforehand, and the blocks were read back afterwards. The streaming used `adb exec-in dd … seek=`, with no temporary file on userdata.
      - **The backup:** the untouched pre-change copy is `out/datavol/m4-gpu121-data.img`, and the change is `lsreset-runs.json` + `lsreset-data.img`.
      - **The result:** `lsd` rebuilt the database ("_CSStoreCreateWithURL failed … couldn't be opened", then new files dated during the boot). The same errors came back: `pkd` "outside containing apps" 141 times, `lsd` "Failed to fetch app bundle unit" 192 times, `chronod` "Unknown extension process" 63 times. The frame at 208 s was the lock screen.
      - **Registration itself succeeds:** `installd`'s transaction log has `com.apple.AppStore` "Registered bundle status = success", then `com.apple.AppStore.Widgets` "registered app extension". So the records are written; the lookup of an extension's parent app fails.
      - **The 19 "Unable to create bundleRef"** come while `lsd` registers CoreTypes, before the apps, so they may be unrelated.
      - **Leads:**
        - Personas: every registration logs "Unknown Persona", and `lsd` keeps failing "Failed to fetch persona generation from usermanagerd: (null)" (228 times across boots). LaunchServices scopes records by persona, so a lookup under the owner's persona would find no containing app.
        - Placeholder apps: the deletable system apps (Clock `com.apple.mobiletimer`, Weather, …) register as `SystemAppPlaceholder`, which means not installed, so their widgets can't run anyway.
    - **No personas exist at all (`m4-gpu123`..`126`, 2026-11-19):**
      - **The tools:**
        - `patches/xnu/s9-persona-log.patch` logs `persona()` syscalls (`s9persona:`; with `exec-log>=1`, the first 96 calls, and launchd's FIND_BY_TYPE at most 3).
        - `KeyStoreProbe.cpp` logs the first 48 refused AppleKeyStore calls (`s9aks: <proc> selector N refused`).
      - **Nobody ever calls `kpersona_alloc` (op 1/2).** These lookups all fail with ESRCH:
        - launchd FIND_BY_TYPE for type 6 (SYSTEM_PROXY) and PIDINFO;
        - `runningboardd` INFO, about 80 per boot;
        - GET from `securityd`, `lsd`, `audioaccessoryd` and `CloudKeychainProxy`.
      - **`usermanagerd` runs and stays quiet.** It runs as a boot task (exit 0) and then as a daemon. It makes no persona syscall, no AppleKeyStore call is refused for it (only `profiled` 31, `sharingd` 57 and `SpringBoard` 135 are refused), and it logs nothing in iOS's unified log. `/var/keybags` stays empty: there's no `persona.kb`.
      - **The owner-management skeleton didn't change that (`m4-gpu126`).**
        - Our Data seed lacked the empty directories that UniXNU's `scripts/prepare-offline-data.py` adds "so usermanagerd can create its own … personas": `db/dslocal/nodes/Default/{users,groups,config}`, `PersonaVolumes`, `preboot`, `Library`, `keybags/backup` and `containers/Data/Application`.
        - I added them on an APFS clone (the same owners-off way as `make-data-ramdisk.py`). Only the 175 changed blocks (15 runs) went to #32, with the same pre-check and read-back as above.
        - The backup is `out/datavol/m4-gpu125-data.img`, and the change is `persona-skel-runs.json` + `persona-skel-data.img`.
        - The result was the same persona calls, no ALLOC, and blank white widgets in the frame at 188 s (`out/logs/m4-gpu126.frame.png`).
        - `make-data-ramdisk.py` should still get these directories, so a fresh seed matches.
    - **The cause: Data was published as ephemeral (fixed in `m4-gpu127`, 2026-11-19).**
      - **What the code does:** `usermanagerd`'s `main` (Ghidra, `/usermanagerd` in the open project) runs its session setup (`FUN_10001bac0`: EARLYBOOT setup, "Regular mode Setup", "creating new set of default personas", then `kpersona_alloc`) only when two checks are both false:
        - `IODeviceTree:/product` has `boot-ios-diagnostics`;
        - `os_variant_uses_ephemeral_storage("com.apple.mobile.keybagd")`, i.e. `hw.ephemeral_storage`.
      - **Why it was skipped:** UniXNU's `devicetree.py` puts `ephemeral-storage = 1` in `/chosen` whenever the payload has a Data ramdisk and `[payload.adt] persistent_data` isn't set, and ours wasn't.
      - **`usermanagerd`'s own log:** it keeps one at `/var/logs/usermanagerd.log.0` on Data, not in the unified log. Every boot there goes straight from "Starting usermanagerd..." to "could not find the requested session" and "NO PERSONAL PERSONA found", with no setup lines.
      - **The fix:** `board.toml [payload.adt] persistent_data = true`, since Data does persist on #32. The payload's `ephemeral-storage` count went from 2 to 1; the one left is XNU's lookup string.
      - **`m4-gpu127`:** `usermanagerd` ALLOCs five personas: System 99 and 100, Default 1000 (uid 501), and system-proxy 199 and 200. launchd's FIND_BY_TYPE and INFO now succeed.
      - **The widgets are still blank white** (frame at 189 s, `out/logs/m4-gpu127.frame.png`). So personas alone don't fix them, or they need another boot to take effect: LaunchServices' records were made with "Unknown Persona".
    - **iOS's log after the persona fix (`m4-gpu127`, 2026-11-19):**
      - **The persona errors are gone.** Counted against `m4-gpu122`'s last boot:
        - `lsd` "Failed to fetch app bundle unit": 192 before, 0 now;
        - "Failed to fetch persona generation": 4 before, 0 now;
        - "Unknown Persona": 3609 before, 161 now.
      - `/var/keybags` now holds `persona.kb` and `usersession.kb`.
      - **The widget failures are unchanged:** `pkd` "outside containing apps" 141 times, `chronod` "Unknown extension process" 63 times, WidgetRenderer "Content load failed" 52 times.
    - **What pkd tests (Ghidra):**
      - The rule is in `PlugInKitDaemon`, which the SystemOS image has as a standalone file at `System/Library/PrivateFrameworks/PlugInKitDaemon.framework/PlugInKitDaemon`. Its strings are there, unlike the shared cache.
      - `-[PKDPlugIn diagnose]` rejects a plug-in when `containingUrl` is nil and its path doesn't start with `/System/`.
      - `-[PKDPlugIn initWithLSData:…]` sets `containingUrl = [[proxy containingBundle] bundleURL]` from LaunchServices' `LSPlugInKitProxy`.
      - So LaunchServices hands pkd the extensions (for example `/Applications/Batteries.app/PlugIns/BatteriesAvocadoWidgetExtension.appex`) with no `containingBundle`. Registration itself reports success (`m4-gpu122`).
      - Most of Apple's apps sit in `/Applications` on the OS volume, so none of their extensions pass.
    - **Where LaunchServices drops the link (Ghidra, 2026-11-19):**
      - **The CoreServices binary:**
        - macOS's `/usr/lib/dsc_extractor.bundle` (`dyld_shared_cache_extract_dylibs_progress`, via a 10-line C wrapper) extracted the SystemOS cache to `out/dsc-extract/`.
        - The extracted `CoreServices` has full symbols, so use `nm` on it for addresses. Ghidra's analysis of it is partial, and many methods decompile only by address.
      - **How the containing app is filled in:**
        - `-[LSPlugInKitProxy _initWithPlugin:andContext:applicationExtensionRecord:resolveAndDetach:]` sets `_containingBundle = [[appexRecord containingBundleRecord] compatibilityObject]`.
        - `-[LSApplicationExtensionRecord _containingBundleRecordWithContext:tableID:unitID:unitBytes:]` (0x187c819e8) returns a record only if the plug-in's unit data at +0xe0 names a bundle unit (`_LSBundleGet`), and that bundle's field +0xa8 is 2. Field +0xa8 is presumably the bundle class (application).
        - So either the extensions were stored with no parent unit, or their parent isn't class 2.
      - **A clue from `lsd`'s registration (`m4-gpu122`):**
        - `com.apple.Batteries` is registered on its own ("begin inspect System" … "registered app bundle" … "end inspect System").
        - Then each `.appex` is registered as a separate item ("begin inspect PluginKitPlugin" … "registered app extension").
        - The extensions may be registered as standalone plug-ins with no parent unit. That's the likely gap, but not yet confirmed.
    - **Confirmed in the database (m4-gpu127's Data copy, 2026-11-19):**
      - **The store:** `com.apple.LaunchServices-5028-v2.csstore` under `/var/mobile/Containers/Data/InternalDaemon/8D9068FF-…/Library/Caches/`.
      - **Its layout:**
        - The magic is `bdsl`.
        - Each table is a unit with a 64-byte name, and its hash map (unit ID → file offset) is at table+0x4c.
        - A unit is `{u32 0x40000000|id/4, u32 size, data}`. The rule is from `CSStore2::Store::getUnit`.
        - Strings live in the `<string>` table; odd string IDs are inline.
        - The reader is about 20 lines of Python (my scratchpad's `tools/cs.py`, not kept).
      - **The parent field is 0 in all 487 Plugin records.** That includes the three Batteries widgets.
        - The Batteries Bundle record (unit 0x8c) has class 2 at +0xa8, so it would qualify as a parent.
        - No plug-in record references any bundle unit.
      - **What the records hold:**
        - Their aliases are plain paths: `/Applications/Batteries.app/` and `/Applications/Batteries.app/PlugIns/BatteriesWidgetExtension.appex/`.
        - Every bundle's container is unit 4, the only one. It's mounted, with volume ID 0x00000000_01000022 (bytes `13000100 22000001 00000000 04000000 00000000`; the volume ID is +4/+8).
    - **Where the parent comes from (`lsd`, registration action 0xcc, `__LSServerItemInfoRegistration` 0x187d9a908):**
      - **For a new plug-in:**
        - lsd cuts the path at the last `.app/` (CFString at 0x1e6495658) and makes an FSNode for that path.
        - It looks the node up with `_LSBundleFindWithNode` and passes the bundle unit it finds through `__LSRegisterPlugins` (arg 3) and `_LSRegisterPlugin` (arg 7) into the record's +0xe0.
      - **For a plug-in that's already known,** it keeps the old record's +0xe0. So a 0 stays 0 until the database is rebuilt.
      - **How `_LSBundleFindWithNode` matches:**
        - It binds bundles by the node's name, then runs `_LSBundleMatchesNode` → `_LSAliasAndInodeOnContainerMatchesNode`.
        - That check needs the bundle's container to be mounted, and the container's volume ID to equal `[node getVolumeIdentifier:]` (a URL resource value).
        - It also needs `_LSAliasDataMatchesPath_NoIO(alias, [node canonicalPathWithError:])`.
        - On a miss it logs only at debug level, which isn't persisted, so there's nothing in the unified log.
      - **What hasn't failed:**
        - The paths in the System image are real directories (no symlinks).
        - The container's volume ID comes from the same `getVolumeIdentifier:`.
        - No log line shows `/Applications` under another prefix.
        - So the miss is a runtime difference: the volume ID that a node under `/Applications/…app/` reports, its canonical path, or the name lookup. Static reading can't tell which.
    - **The runtime values (`m4-gpu128`, `patches/xnu/s9-lsnode-log.patch`):**
      - **What the patch logs:** `s9lsnode:` lines, with exec-log=1, for `getattrlist`/`fsgetpath`/`F_GETPATH` on paths under `Batteries.app` in lsd, pkd, chronod, SpringBoard and installd.
      - **Only SpringBoard looked it up:**
        - The path came back as `/Applications/Batteries.app`.
        - The mount fsid was `01000026:00000018`, on `/` from `/dev/disk4s1`. With `FSOPT_RETURN_REALDEV`, APFS's `va_fsid64` is the same, and the mount isn't a union.
        - So the canonical path is right.
    - **The cause: `/` is the Cryptex (m4-gpu129..132):**
      - **My first reading was wrong.** I took the System volume's dev to be moving between boots (m4-gpu128). It doesn't move: it's 0x01000026 on every boot. 0x01000022 and 0x01000024 are the Cryptex and Data volumes, whose disk2/disk3 order swaps between runs.
      - **What m4-gpu131 shows:**
        - UniXNU mounts the System Cryptex (`disk3s1`) as a union over `/`, with `MNT_UNION` (flag 0x14809021).
        - So getattrlist of `/` reports the Cryptex's fsid, 01000024:00000018, to lsd, pkd, chronod and SpringBoard. lsd's `fsgetpath(01000024, 2)` returns `/`.
        - `/Applications/Batteries.app` is on the System volume (`disk4s1`, 01000026).
      - **Why that breaks the link:** LaunchServices files every system app under the volume record for `/`, which holds the Cryptex's ID. `_LSBundleFindWithNode` needs that ID to equal the app node's, so it never matches, even in the boot that builds the database.
      - **Pinning the fsid failed (m4-gpu129 and 130, `s9-fsid-pin.patch`, now removed):**
        - The pin set a fixed fsid at `mount_list_add`, from each volume's UUID.
        - Pinning every APFS volume stalled userspace about 33 s in: the unified log stops there, 154 processes started, and there was no display.
        - Pinning only the root still left the display off, and mediaserverd aborted 17 times: its Metal pipelines failed ("fragment function" asserts).
        - Changing a volume's real fsid breaks Metal and media, so the fix doesn't touch it.
      - **The fix:** `patches/xnu/s9-ls-root-fsid.patch` (`s9lsrootfsid=0` turns it off).
        - For lsd only, getattrlist on the root vnode of a union mount over the root file system reports the covered mount's fsid. That's the System volume's: `va_fsid64`/`va_fsid`, and the packing mount for `FSOPT_RETURN_REALDEV`.
        - Calls that ask for volume attributes, statfs, and every other process are unchanged.
        - **Tested in m4-gpu132:**
          - `s9lsroot:` lines show lsd getting 01000026 (`disk4s1`) where it used to get 01000024.
          - Boot was healthy: 87 swaps, 557 execs, no mediaserverd aborts.
    - **After the reset, widget extensions run (`m4-gpu133`, 2026-11-19):**
      - **The reset:**
        - I deleted both csstore files on an APFS clone of the `m4-gpu132` copy and wrote back 178 blocks (36 runs).
        - Every run was checked against the phone beforehand and read back afterwards.
        - fsck's 89 orphan xattrs were already in the original copy.
        - The untouched copy is `out/datavol/m4-gpu132-data.img`; the change is `lsreset2-runs.json` + `lsreset2-data.img`.
      - **The rebuilt database:**
        - Container 4 is now the System volume (0x01000026).
        - All 146 plug-ins inside an `.app` have a parent, for example the three Batteries extensions → unit 0x8c, `com.apple.Batteries`. The other 345 are under `/System/Library` (frameworks), where pkd doesn't need one.
        - Safari's `SafariWidgetExtension` sits in `/Applications/MobileSafari.app` on the System volume, so it's covered too.
      - **The unified log:**
        - pkd's "outside containing apps" rejections went from 141 (`m4-gpu132`) to 0.
        - chronod now launches the widget extensions as XPC services: `com.apple.Batteries.BatteriesWidget` (pid 236, via runningboardd) and the Batteries Avocado, Photos Relive, Sleep, Game Center, Screen Time and Safari Reading List extensions. It builds their timelines.
        - SpringBoard falls back to each widget's default intent ("Archived widget intent data not found").
        - lsd still logs "Failed to fetch app bundle unit … for extension point" 192 times.
      - **Not seen on screen yet:**
        - `m4-gpu133`'s frame at 150 s is the lock screen ("Press home to open"); rebuilding the database made the boot slower.
        - In `m4-gpu134` the display stopped compositing at 77 s, after 18 swaps, so no frame was captured.
        - At about 280 s, `m4-gpu134` ran ~3,600 GPU interrupts with no display swaps: offscreen work, possibly widget rendering.
    - **Next:**
      - Capture a frame while the home screen is up (an earlier `s9frame`, or one taken right after the auto-home presses), to see whether the widgets now draw.
      - Find out why the display stops compositing after ~77 s in `m4-gpu134`.
      - Pick a widget whose app is really installed (App Store, Batteries) to test with.
      - Check whether the widget grid's overlap comes from the panel's aspect (the scaling choice in "Scaling, touch, performance").
  - G4: frames waited up to a second for the GPU because of its ~9.6 MHz clock. Fixed by the DCVS vote, the DDR vote and the governor's boost: the longest wait is now ~24 ms (`m4-gpu117`).
  - Check the picture by eye once (the halves in order, no tearing).
  - The DDR table's SN7 and ACV BCMs still carry "off" votes; their sdm845 bus widths and ACV's enable mask aren't known.
  - Make `leafPhysical` (or a GPU table walk) work for a client VM.
  - The stall handler's bus drain: `package/NativeAdreno-a630-vbif-drain.patch` (the VBIF halt) is in the build. It has never run, because no recent run kicked or drained.

**The IB dump, now:**
- **The driver's lock** stays taken after the CP error (a fence wait pausing with it held, over 30 s in `m4-gpu70`). After 10 busy tries the dump reads without it.
- **A client's BO has no kernel mapping,** so the VM reads it through `native_adreno_dram_read32`, which this board never set (`m4-gpu72`: `kIOReturnUnsupported`). `dumpRead32` (one page mapped uncached at a time) is installed only for the dump.
- **Turnip's job in `m4-gpu72`:** fence 11, a single IB at 0x100027000 of 166 dwords. The CP's IB1 pointed at that same IB with 0 remaining, so the CP had fetched all of it.
- **The words themselves haven't come back yet:** 73 panicked during the dump's first step, and 74 never ran Turnip.

- the device info for A630: chip id 0x06030001, GMEM 0x100000, UCHE GMEM base 0x100000, highest bank bit 15, UBWC swizzle 6, no macrotile.

- **The loop on a cold reset is fixed:**
  - `once.sh`'s `run ftest_check1 ftest_check2` stopped at the first check whose last `if` was false, so the second four markers never counted. Each check now has its own `run` (`freeze-test.sh` too).
  - With `UFSLOG=1`, U-Boot also counts the run as over once #32's log area holds `S9UF` (`part start scsi 0 unixnu-data`, `scsi read`, `itest.l`; checked on the phone with `env export` + `scsi write` of its variables).

## Scaling (2026-11-20, `lb1`, `fill1`)

- **What iOS saw before:** the GOP mode went straight through as the display (1440 x 2960 at 2x, so 720 x 1480 points). The unified log (`m4-gpu127`) shows "logical screen class '720w-1480h@2x~ipad'". The IPSW only has wallpaper bundles for `1024w-1366h` and `834w-1112h`, so the wallpaper was black. CoreUI rejected `artwork-device-subtype = 2048` 401 times ("not a matching pair ... Assuming subtype should be 0"). The boot progress window logged "Unsupported screen class -1", and the widget grid overlapped. Touch was scaled to the whole panel, and backboardd's `normalizedDigitizerRect` is {0,0,1,1}.
- **The scaler path (built):** VIG0/VIG1's QSEED3 scalers (version 0x1003 at VIG + 0xa00) fit a surface of another size to the panel's width, as mainline msm programs them: bilinear with no LUT, phase steps in 2^21 units, preload 4/3, the pixel-extension override. Each pipe takes half the surface; the rows above and below show the mixer's black.
  - `NativeLegacyDisplay.cpp` (diff in `UniXNU-star2qlte/patches/gop-framebuffer.diff`): `dpu-letterbox-w=`/`-h=` (with `dpu-scanout=2`) publish that size instead of the GOP mode's. `flip()` asks the board's hook for the scaled geometry on a surface and UEFI's geometry for the boot memory (blank swaps). A frame that can't be scanned out directly is let go, since no copy fits the boot memory; it's counted in `native_legacy_letterbox[2]`.
  - `Sdm845UfsProbe.cpp` `native_ufs_dpu_letterbox`: mode 0 checks the fit, 1 programs the pipes, 2 restores UEFI's registers (saved at the first mode 1). `native_ufs_dpu_band` gives the picture's panel rows to `Sdm845TouchProbe.cpp`'s `touchY`, which maps touches into them; a touch on the black rows counts as the picture's edge. `native_ufs_dpu_intr` reads the MDP's interrupt bits for the `s9lb:` line every 60 s (it always reads 0; not useful yet).
  - `board.toml`: `artwork-device-subtype` 2048 → 2224 (the iPad Pro 10.5", iPad7,3, which this IPSW serves).
- **`lb1` (`xnu-lb`, 1668 x 2224 = 834 x 1112 points, on 1440 x 1920 from row 520):** it worked. No frames let go, no panic, and Settings opened in iPad split view (`out/logs/lb1.frame.png`; the black column on its right is the surface's row padding). The owner saw it, and **rejected the black bars**.
- **`fill1` (`xnu-fill`, 1668 x 3196 = 834 x 1598 points, on 1440 x 2759 from row 100):** the owner wanted the panel filled except its rounded corners. The 100 rows at the top and bottom look right by eye. Opening Settings killed the UI. backboardd died with SIGSEGV at about 136 s: a NULL dereference inside Turnip (`libvulkan_freedreno`) called from `NativeAdrenoMetal`. The respawned backboardd then hit a SIGBUS in CoreAnimation's software renderer (`CA::OGL::SWContext::set_surface` → `bzero`, 65 bytes past a 16.4 MB CoreAnimation region). Everything was killed for "backboardd respawn". The crash reports are on #32 under `mobile/Library/Logs/CrashReporter/backboardd-2026-11-18-100201.ips` and `-100354.ips` (copy in `out/datavol/fill1-data.img`). The likely factor is the surface size: 5.33 M pixels, against 3.71 M (`lb1`) and 4.26 M (the old native mode), both stable. Not proven with one run.
- **`full1` (`xnu-full`, 1440 x 2760 = 720 x 1380 points, placed 1:1 in rows 100-2859, the scalers off): the geometry in use.** The owner chose it after `fill1`. Settings opened and stayed open, and the owner called the scaling good to work with. The log has no panic and no exit of backboardd, SpringBoard or Settings, and no frames were let go (1985 flips by 360 s). The frame at 187 s (`out/logs/full1.frame.png`) is Settings in split view with Control Center open, laid out cleanly. The pixel count (3.97 M) is under the old native mode's.
- **Leads (from the ASoftware repos, github.com/alpersamur3/asoft-ios and asoft-ios-android; iOS under QEMU; check each licence before copying):**
  - MobileGestalt caches the screen in `private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache/Library/Caches/com.apple.MobileGestalt.plist` (CacheExtra records: u32 width, height, pitch, f32 scale). `fill1-data.img` holds copies for 1440x2960, 1668x2224 and 1668x3196, all CacheVersion 21H461, so iOS 17 rewrites it on a size change. Moving it aside before the first boot at a new size would rule it out.
  - Their iOS 26 renders Metal through Turnip at 1179x2556 (metal2vulkan, reims-vgpu, `ios26/graphicloader/main.mm.patch`). Look there for a surface-size or memory limit before debugging the `fill1` Turnip crash.
- **Still to do:** iOS has no wallpaper bundle for `720w-1380h@2x~ipad`, so the wallpaper stays black, and the home-screen widget grid isn't checked at this size. The 834-point surface's backboardd crash (`fill1`) is unexplained.

## Lost logs (2026-11-11, `m3-smp1`, `m3-pdata1`..`4`, `m3-check1`/`2`, `m3-reset1`)

- **Not a regression of the menu or args changes.** `m3-check2` booted with m3-scale1's timeouts and args. It reached iOS and kept a log, but with flipped bits throughout: its header read `S9HNULOG`. m3-scale1's own log has flips too ("Bov 11"). `xnu-log.py` now accepts the magic within 6 bits and assumes the 64496-byte ring; that recovered `m3-check2` and `m3-pdata3`.
- **The cause is DRAM decay across the reset.** Lineage's PMIC reports "Hard Reset and 'cold' boot" and a power-off from PS_HOLD. When the zone headers decay, Lineage's ramoops drops the zones, and `pmsg-ramoops-0` is missing (the 62-byte `.pmsg` files are cat's error). U-Boot's marker survives because it keeps eight copies. The decay looks worse when the phone is warm from back-to-back runs (unconfirmed).
- **`s9reset=1`** (`Sdm845UfsProbe.cpp`, `psciReset`) ends a run with PSCI SYSTEM_RESET2 (warm) or SYSTEM_RESET when feeding stops. TZ has no SYSTEM_RESET2 (`PSCI_FEATURES` -1), and SYSTEM_RESET never returned (`m3-ulog2`). The phone then came back only about 5 minutes later, so the card's entries leave it off.
- **The fix: the log on UFS** (`s9datalog=1`, `ufsLogFlush`, `ufs-log.sh`). The last 16 MiB of #32 sit past a 4080 MiB container (seed `out/data/data-4080-seed.img`, volume `3BB22090-6CB5-460B-A6A8-CA5B47B298CD`). XNU copies the pmsg area there every 5 s and once more as the run ends, alternating between two slots. `timed-run.sh` clears the slots before an entry with `s9datalog=1` and uses the UFS copy afterwards, keeping DRAM's as `.dram.pmsg`.
  - `m3-ulog1` (first boot from the new seed): DRAM's pmsg was empty again, and the UFS copy was clean.
  - `m3-ulog2` (second boot, from the persisted Data): clean too. By 120 s it had 10 swaps against 6 on the first boot. The full timing comparison is still to do.
- **The linear log (2026-11-15, `m3-linlog1`):** with `s9datalog=1` the whole console now goes to UFS, not just pmsg's 64 KiB ring.
  - `s9-pmsg-console.patch` also keeps every console byte, from the first `kprintf`, in an 8 MiB buffer (`s9_lin_log`, zero-fill; `s9_lin_get`).
  - `ufsLogFlush` appends the new 4 KiB blocks of it to #32's log area, from block 130 after the two pmsg slots, then writes a header block ("S9LINLOG"). It rewrites the last two blocks each round. The watchdog thread now copies every 2 s instead of 5 s.
  - `ufs-log.sh lin <out>` reads it, and `clear` wipes its header too. `timed-run.sh` makes it `<name>.xnu.txt` and keeps the ring's text as `<name>.ring.xnu.txt`.
  - `m3-linlog1` (`ENTRY=xnu-data`): copy 41 at 37 s, 37,069 bytes, the same text as the ring's (37,088 written).
  - That run is short: since the GPU work, `xnu-data` carries `s9gpu=7`, which ends a run 5 s after the probe unless `s9gpustop=0` (added because the ring hid the probe's lines, `m4-gpu37`..`43`). With the linear log that's no longer needed.
  - `m3-linlog2` (`ENTRY=xnu-data1`): 67,979 bytes written. The ring kept 64,496; the linear log kept all of it (1,124 lines, copy 129 at 293 s). The ring had lost 36 lines (232–269: APFS's SystemOS mount-complete through the `s9ufsblock` media list). This is the first run past 64 KiB with nothing lost.
  - That run also ended abruptly at about 293 s, despite `s9wdog=900`: no end line, mid-boot (Home press 2, xpcproxy). Earlier runs ended like that with 5 s copies too (`m4-gpu66`, `67`, `71`, `75`), so the 2 s interval isn't shown to be the cause; it isn't ruled out either.
  - Limits: kernel console only. A panic between copies loses up to the last 2 s, so panic text still comes from pmsg and the panic region.
- **Ways forward:**
  - set the PMIC's PS_HOLD reset type to warm over SPMI before the reset (Linux's `qcom,pon` does this for a reboot);
  - or keep XNU's console on UFS: a raw log area at the end of #32, with the APFS container made that much smaller (a re-seed), which Lineage reads with `dd`.

## Why SpringBoard traps (2026-11-11, `m3-sb1`)

`UniXNU-star2qlte/patches/xnu/s9-trap-log.patch` logs the first 24 user `brk` traps when `exec-log>=1`. Each record gives the process, PC/LR/SP, x0–x3 with any C string they point to, the shared-cache slide and the user frame chain. `UniXNU-star2qlte/scripts/dsc-symbolize.py` names those addresses from the SystemOS image's shared cache and its `.symbols` file, with no `ipsw` needed. Attach `out/root-image/unixnu-systemos.img` read-only and pass it `System/Library/Caches/com.apple.dyld`, the slide and the addresses.

- **SpringBoard:** `x0 = "failed to find the main CADisplay"`, trapping in FrontBoardServices, called from `+[FBDisplayManager sharedInstance]` ← `FBSystemShellInitialize` ← `SBSystemAppMain`.
- **mediaserverd:** the same string, from CMCapture's `fcdlm_createLayoutMonitorForExternalDisplay` ← `FigCaptureSessionServerStart` ← `FigMediaServerStart`.
- **liveactivitiesd:** a Swift trap (`brk #1`) in SessionSyncEngine, called from SessionCore. Its symbols are stripped, so the cause isn't known; it is likely downstream of the missing display.

So iOS needs a display. UniXNU's `GopFramebuffer` component (`drivers/GopFramebuffer`, supporting `ipados-17.7.11-21H461`, verified on sheng) publishes the UEFI GOP framebuffer as a MobileFramebuffer. Docs: `docs/porting/display.md`. Sheng's board side, in `../unixnu-ref/sheng`:
- `scripts/build-gop-legacy-display.py` (349 lines) qualifies the display ABI against the prelinked kernelcache and builds the late archive;
- `package/LegacyDisplayProbe.cpp` (738 lines);
- `CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y`;
- the `offline-legacy-*` and `offline-mobile-graphics-*` boot-args.

## The display (2026-11-11, `m3-disp1`..`m3-lsd2`)

UniXNU's GopFramebuffer now presents the UEFI GOP framebuffer to iOS as an IOMobileFramebufferLegacy display: 1440 x 2960 at `0x9d400000`, 2 pixels per point, with the CPU copying each frame.
- **Board side:**
  - `UniXNU-star2qlte/scripts/build-gop-legacy-display.py` and `package/LegacyDisplayProbe.cpp`, trimmed from UniXNU-sheng 14bf88a to the display only;
  - `GopFramebuffer` in `board.toml`'s components, and `CONFIG_XNU_NATIVE_LEGACY_DISPLAY`;
  - sheng's `offline-mobile-graphics-*` and `offline-legacy-*` boot-args on the `xnu-root` entry.
- **Candidate and audit:** the recipe's audit uses this board's own prelinked kernel (`kernel/kernel.macho`) as its candidate. Its IOMobileGraphicsFamily executable is the qualified one (`2e044ee6...`), and every original address sheng binds checked out on our kernelcache.
- **Missing weak imports:** the kernel's static link refuses undefined weak imports, so sheng-only ones get "absent" stubs in `absent-weak.S`: boot progress, Adreno fences (reporting no GPU work outstanding), GPU trace, DPU scanout and the request layout.
- **Diagnostics:**
  - The probe's `s9fb:` monitor logs the swap, copy and client counters and a sample of the framebuffer every 60 s, plus a text map of each new frame.
  - `s9fbtest=1` paints test bars.
  - `patches/xnu/s9-proc-watch.patch` adds `s9watch=<process>`: that process's first four threads every 20 s, with user backtraces for `dsc-symbolize.py`.
- **Runs:**
  - `m3-disp1`: SpringBoard and mediaserverd no longer trap. iOS opens the display and six full-screen frames are copied (17,049,600 bytes each, about 45 ms).
  - `m3-disp2`: a panic in the test code (a physical-address cache clean outside XNU's RAM; fixed).
  - `m3-disp3`: the test bars show on the panel, so the panel displays framebuffer writes after ExitBootServices. iOS's frames are black with a small white element.
  - `m3-disp4`: a hang at about 195 s, as dyld finished with the shared cache, before any frame; not seen again.
  - `m3-disp5`: the panel shows the Apple logo (seen on the phone). SpringBoard's main thread waits in a synchronous call to LaunchServices (`__LAUNCH_SERVICES_WAS_ASKED_TO_PERFORM_BLOCKING_IO_ON_THE_MAIN_QUEUE__`), with `BKSDisplayServicesStart` and `FBSystemShell` earlier on its stack.
  - `m3-lsd1` (1200 s): still only the 6 logo frames. pmsg's 64 KiB ring overflowed.
  - `m3-lsd2`: `lsd` is seeding its database. Clients wait in `__LAUNCH_SERVICES_CLIENTS_ARE_WAITING_FOR_THE_DATABASE_TO_FINISH_SEEDING__`, while its seeding thread is busy: container queries to containermanagerd, then app `Info.plist` loads through InstalledContentLibrary. It is slow, not stuck: the Data volume is in RAM, so every boot is a first boot and seeds again, on one CPU with 15 MiB/s storage.
- **Still crashing:** liveactivitiesd (a Swift trap in SessionSyncEngine).

## The lock screen (2026-11-11, `m3-long6`..`m3-aks3`)

- **`m3-long1`..`m3-long6`:** the 192 MiB Data volume filled up (ENOSPC) within 20 minutes, so it's now a 1 GiB RAM disk (`s9datamib=1024`, `scripts/make-data-ramdisk.py --container-mib`, image `out/data/data-1g.img`). After that, lsd finishes seeding in about 10–13 minutes, and SpringBoard's main thread waits in ChronoServices' `_subscribeToExtensions`, a synchronous XPC call to chronod. chronod waits on ActivityKit, which waits on liveactivitiesd, and liveactivitiesd traps on every start. Turning it off in `disabled.plist` does nothing: this launchd starts system LaunchDaemons regardless (`m3-long6`).
- **The cause:** liveactivitiesd's trap (`brk 1` in SessionSyncEngine, inside a `dispatch_once`) is a Swift force-unwrap of `MKBEventsRegister (queue, block)`. MobileKeyBag's `MKBEventsRegister` returns NULL when `IOServiceGetMatchingService (IOServiceMatching ("AppleKeyStore"))` finds nothing, and this board has no SEP and no AppleSEPKeyStore. (Found by disassembling around the trap, via `scripts/dsc-symbolize.py`'s cache reader and Homebrew's `llvm-mc`.)
- **The fix (`m3-aks1`):** UniXNU's AppleKeyStoreState component, with `package/KeyStoreProbe.cpp` (sheng's, trimmed). The probe publishes the owned `AppleKeyStore` on IOResources from `native_legacy_display_late_probe`, enabled by `offline-key-events=1 aks=1 aks-sls=3` (no passcode). Its device ID is a fixed board constant, never the chip ID. Every 60 s, `s9aks:` logs opens and selector counts (`m3-aks1`: 82 opens, 572 calls, selectors 0, 7, 10, 11, 17, 31, 35…). Nothing traps any more, and PosterBoard and CollectionsPoster (the lock-screen wallpaper) start.
- **Idle sleep (`m3-aks1`):** about 14 minutes in, iOS idle-slept the system (`Idle Sleep`, `IOCPUSleepKernel enter`). This board can't wake from that, so the watchdog reset it. `board.toml [adt.defaults.u32] sleep-disabled = 1` (as on sheng; IOPMrootDomain reads it once boot completes) stopped it in `m3-aks2`.
- **The frames (`m3-aks3`):** the display monitor now checks for a new frame every 5 s and counts every lit pixel, with a bounding box (`s9fb: <t> s: frame N, P pixels lit, box …`). The logo shows from 155 s. Frames 9 and 13 come at 485–500 s, with about 60,000 white pixels at the top, where the clock and date are. Frame 14, at 510 s, is all black. The display's power state never changes (`pm 4/0`), so the black is a drawn frame: iOS turning the lock-screen display off, which it does after a few seconds without input.

## Speed (2026-11-11, `m3-ufsperf1`, `m3-aks2`)

- **`s9ufsperf=1`** logs UFS counters every 30 s: commands, KiB/s, device time per command, polls, and copy time per MiB.
- **`s9ufsspin=1`** polls a command's completion with `yield` instead of `IODelay (2)`, which slept to the next timer tick. A command now takes about 85 µs on the device (earlier estimate: ~8.5 ms).
- **`s9ufscache=1`** copies reads out through a write-back cacheable alias of the DMA data area, invalidated after each command and never written. The write-combined map cost 56 ms per MiB; the alias costs 3.9 ms. Code signing and APFS raised no errors with it in `m3-aks2`/`m3-aks3`.
- **With both on,** the Apple logo shows by about 180 s and the lock screen by about 8 minutes, against about 13 before. Read throughput falls to 1–3 MiB/s once dyld has the shared cache, so the device isn't the limit any more: it's the one CPU (lsd's seeding, launchd, 200 daemons).
- **All eight cores (`m3-smp1`, `m3-smp2`):** card entry `xnu-smp` is `xnu-root` without `cpus=1`, plus `smp=1 armcpu-self-ipi=1`. The DT already had PSCI over `smc` and 8 GIC redistributor frames, and the SoC series has `native-smp-secondary.patch` (DynamIQ numbers cores in MPIDR Aff1). ArmCpu now creates its interrupt controller for one CPU, so the m3-sched2 wait that forced `cpus=1` is gone. The display monitor logs `s9smp:` every 60 s, and in `m3-smp2` all seven secondaries are at step 7 (running), with PSCI CPU_ON answering 0 and each core taking timer interrupts (about 20,000 each by 480 s). SGI 0 counts stay 0, which ArmCpu counts only with `diag=1`. Counted from when the display attaches, the logo comes at 115 s and the lock screen at 250 s (one CPU: 155 s and 485–500 s). The owner saw the clock and the status bar's battery icon (red: there's no battery driver) in `m3-smp1`. That run's pmsg was gone after its reset (Lineage's ramoops found no pmsg record; `s9wdog=900`); `m3-smp2` (`s9wdog=480`) kept its log. Why isn't known.

## Input (2026-11-11, `m3-hid1`, `m3-hid2`)

- **The HID device:** UniXNU's ShengHidInput (`NativeHidInput.cpp`, fetched into `UniXNU/drivers/ShengHidInput` at its pinned revision 71a40e7; it isn't a submodule of that checkout), with `package/HidInputProbe.cpp` (sheng's, trimmed: no touch yet) publishing it on IOHIDResource from the late display probe. `scripts/seed-hid-reference.py` gives its build (`build-sheng-hid-input.py`) this board's prelinked kernel as the reference candidate; that kernel's IOHIDFamily is the qualified one (7e4c5104…). The HID objects go into the late display archive.
- **Arguments:** `offline-hid-input=1 offline-hid-home=1`. With `offline-hid-auto-home=<s>`, Home is pressed that long after the second presented frame, `offline-hid-auto-home-count` times (at most 8), `offline-hid-auto-home-interval` apart (at least 5 s). The card entry `xnu-smp` has 140, 8 and 5.
- **`m3-hid1`** (15 s apart): all 8 presses are delivered (8 down and 8 up reports, no errors). Each one wakes the lock screen ("Press home to open"; frame 25 lights 4.1 million pixels), and it goes dark again before the next press.
- **`m3-hid2`** (5 s apart): the second press of a pair unlocks it, and SpringBoard shows the home screen in portrait. The scaling is wrong.
- **For the real buttons:** HidInputProbe exports `native_buttons_set_sink`, and a button driver calls the sink with report 2's bits (1 Power, 2 Volume Up, 3 Volume Down). sheng's `ButtonProbe.cpp` reads its PMIC's PON over SPMI (arbiter v7, SM8550). SDM845's PM8998 PON is SID 0 at 0x800 (KPDPWR, RESIN) behind arbiter v3, so the register layout differs.
- **For touch:** the HID device already carries a digitizer report fed from `native_touch_seq`, `native_touch_count` and `native_touch_xs`/`_ys`/`_ids`, defined in HidInputProbe.cpp and zero for now. A touch driver fills them and calls the sink registered through `native_touch_set_sink` (a no-op stub for now). The S6SY761 answers on i2c11 (`m4-touch3`). sheng also publishes the digitizer usage pair (0x0D, 4) and Built-In on the event service, which backboardd checks (its `digitizerPairGuard`).

## USB to the Mac (scope, 2026-11-15; stages 0-3 done 2026-11-19: the Mac enumerates it in `m5-usb3o`; stages 4-5 done 2026-11-19: paired, and `idevicesyslog` streams, in `m5-pair3`; stage 6 done 2026-11-19: SuperSpeed in `m5-ss7`)

The goal: the phone shows up on the Mac as an iOS device, so the kernel and userland logs stream live (`idevicesyslog`, Console.app), with no ring loss and no reboot into Lineage per run. The scope's detailed notes (`usb-scope.md`, the Ghidra decompiles) are lost; the main points are below, and the stage results after them supersede them where they differ.

### Stage 0: what UEFI leaves (2026-11-19, `m5-usb0a`)

`s9usbprobe=1` (`package/Sdm845UsbProbe.cpp`, called as `Sdm845UfsBlock` starts, before the GPU probe; card entry `xnu-usb0`, which is `xnu-data` without the display and GPU and with `s9wdog=150`). Read only; each block is read only when its domain and clocks show on. The whole log reached UFS (no ring loss).

- **Power and clocks: all on.** The USB30_PRIM GDSC is on (0xf8222000) and every branch is running: master (0x4221), sleep, mock UTMI, PHY aux, com aux, pipe, cfg_noc and aggre AXI, ahb2phy, clkref. The BCRs are released, the master RCG has cfg 0x108. Stage 2 needs no GCC work.
- **The QUSB2 PHY is powered down.** `PWR_CTRL1` reads 0x23 (bit 0, power down, set): UsbConfigDxe's non-driving value at ExitBootServices, not UsbStartDxe's ReadyToBoot value. The PLL isn't ready (0x1a0 reads 0x64, bit 0 clear). The tuning UEFI programmed is there (PORT_TUNE1..5 0x75 0x29 0xca 0x02 0x03, TEST1 0x90). The PHY's registers are byte-wide: a 32-bit read returns the byte in every lane. So stage 2 has to power the PHY up (clear bit 0, wait for the PLL; if it doesn't lock, Linux's full `qusb2_phy_init`).
- **The QMP USB 3 PHY isn't running:** PCS status 0xa6 (bit 6, PHYSTATUS, still set). USB 2 first therefore also needs QSCRATCH `GENERAL_CFG` (0x4 now) switched to the UTMI clock, as QcomDwc3's `selectUtmiClock` does.
- **DWC3 is halted and clean:** GSNPSID 0x5533300a (3.00a), GCTL 0x102000 (device role, PWRDNSCALE 2), DCTL 0xf00000 (RUN_STOP 0), DSTS DEVCTRLHLT 1, DCFG 0x80804 (SuperSpeed), the event buffer registers all 0, DEVTEN/DALEPENA 0, no endpoint commands. GUSB2PHYCFG 0x2500 (ENBLSLPM set, SUSPHY clear), GUSB3PIPECTL 0x3080002. GHWPARAMS0..7 are in the log. Over 4 s with the Mac on the cable nothing changed (GEVNTCOUNT 0). AppleUSBXDCI's own `controllerReset` can start from this.
- **VBUS override is set:** QSCRATCH HS_PHY_CTRL 0x10100000 (bits 20 and 28), SS_PHY_CTRL 0x1000000 (bit 24).
- **SMMU:** SID 0x740 has a group of its own, SMR7 0x80000740 (mask 0), S2CR 0x1: translate through bank 1, the SD card's bank. Bank 1 is stage 1 with stage 2 bypass, AArch64, and translation off (SCTLR 0xe0), so DMA addresses are physical but the master is non-coherent. Nothing in XNU uses the SD card, so bank 1 (or a bank of USB's own, through S2CR7) can take the identity stage-1 table with write-back inner-shareable attributes that QcomDwc3's `smmuIdentity` builds. That is the DMA-coherence fix the plan names.
- UsbStartDxe's `DEBUG_INFO` lines don't reach RtLogDxe's log, but its SMR and VBUS writes are there.
- Unrelated: at ~60 s a stackshot that osanalyticshelper asked for faulted in `stackshot_thread_wait_owner_info` (kern_stackshot.c:4307, far 0x8). XNU reported it as a panic and carried on; the run went on to the watchdog at 150 s.

### Stage 1: the 21H461 ABI, read from the kernelcache (2026-11-19)

Checked statically against kernelcache f18b4df8 (Python over the Mach-O; Ghidra wasn't needed). Recorded in `UniXNU-star2qlte/scripts/usb-xdci-21H461.json`.

- HANDOFF's facts hold: AppleUSBXDCI is 0x2440 bytes; the vtable at 0xfffffff006ef3710 has 267 slots, with `__cxa_pure_virtual` (0xfffffff0077785e0) at 179, 255–258, 264 and 265. AppleT8011USBXDCI overrides exactly the listed slots (and has a 268th of its own).
- Bindings for a subclass: metaclass 0xfffffff007b29010, protected constructor C2 0xfffffff0065420b4, D2 0xfffffff0065420d4 (D1/D0 are BRK traps), the IOUSBDeviceController metaclass 0xfffffff007b1a4c8.
- T8011's `start` (slot 86) maps its provider's memory index 0, keeps the map at +0x230 and its address at +0x238, then calls `AppleUSBXDCI::start`; QcomDwc3's `start` does the same at +0x448/+0x450.
- Slot 258 (parameters) is one 16-byte store of {4, 750, 16, 3} to +0x2410; 264 and 265 are `ret`.
- Names from the kext's strings: slot 263 is `controllerReset` and 196 is `handleUSBReset`. Against sheng's 24A446 names, 255–258 (active, power on, power off, parameters) and 263 (controller reset) are 24A446's 267–270 and 275, shifted by 12. 179 is the same in both.
- QcomDwc3 at the pinned e4efe95 is cloned for reference in `S9+/unixnu-ref/QcomDwc3` (git-ignored), next to sheng's `gen-usb27-abi.py` and `UsbProbe.cpp`.

- **Prelink roots:** `board.toml [os_overrides."ipados-17.7.11-21H461".kernel.prelink] roots` is the profile's list plus IOUSBDeviceFamily, AppleUSBXDCI and AppleUSBDeviceMux (AppleUSBCommon comes in as a dependency). A list replaces the profile's, so keep it in step. Every kext segment of this prelink moves by the profile's slide, −0x1000000 (all 135 extents in `kernel.json`).
- **Verified on the phone (`m5-usb1a`, `xnu-usb0` with `s9usbprobe=2`):** `OSKextLoadKextWithIdentifier("com.apple.driver.AppleUSBXDCI")` returns 0; AppleUSBXDCI's metaclass is at 0xfffffff006b29010 (the recorded address less 0x1000000), 9280 bytes, superclass IOUSBDeviceController (552 bytes); IOUSBDeviceInterface is registered too. AppleUSBDeviceMux isn't loaded until something matches it. The rest of the boot was as before.
- **The header:** `scripts/gen-usb-xdci-21H461.py` writes `package/OriginalUsbXdciABI.h` (AppleUSBXDCI on IOService's 168 slots, the 8 IOService slots it or IOUSBDeviceController overrides, then opaque168..opaque266 with the hooks' signatures) and adds the slot table to the JSON. With no PAC, names only need to be unique. `build-sdm845-ufs-probe.py` binds every AppleUSBXDCI symbol `Sdm845Dwc3.o` uses (102: the slots, C2, D2, gMetaClass, the vtable) and defers its static initializer, as sheng's build does for QcomDwc3. The kernel is built with `-fapple-kext`, so `AppleUSBXDCI::start` and `::controllerReset` calls go through the original vtable.
- Unrelated, seen in `m5-usb0a` and `m5-usb1a`: XNU's stackshot (osanalyticshelper asks for one ~60 s in) panics in `kern_stackshot.c` (a fault in `stackshot_thread_wait_owner_info`, then a "thread wait info count mismatch") and the boot carries on.

### Stages 2 and 3: the driver (2026-11-19, built, first runs below)

`package/Sdm845Dwc3.cpp`, from QcomDwc3 (device role only, no rails, GDSCs, clocks, repeater, retimer or UCSI). A thread started as `Sdm845UfsBlock` starts waits 3 s, then:
- `s9usb=1` (entry `xnu-usb2`), stage 2: SID 0x740's group (SMR7) is pointed at a free bank with QcomDwc3's identity map (DRAM in 1 GiB blocks, Normal write-back inner shareable; `s9usbsmmu=0` leaves UEFI's bank 1); the QUSB2 PHY's power down is cleared (UEFI's tuning kept) and the PLL checked; QSCRATCH is switched to the UTMI clock; the VBUS override set; GSNPSID read through the Apple window.
- `s9usb=2` (entry `xnu-usb3`, `s9wdog=300`), stage 3: AppleUSBXDCI loaded, the classes registered (`preModLoad`, the deferred initializer, `postModLoad`), a `usb-drd0` nub with the window (0x0a60c000, 0x1000) and INTID 165 attached to the platform, `Sdm845Dwc3Xdci` started on it, `AppleUSBCableType` = USBHost and power state 4. Then DCTL, DSTS, DEVTEN, GEVNTCOUNT, DALEPENA, the interrupt count and the bank's FSR every 2 s for a minute.
- The hooks: 179 false, 255 true, 256/257 the VBUS override, 258 {1, 0, 4, 4} as QcomDwc3, 263 the base reset and then QcomDwc3's fixups (GCTL device role, the endpoint count from GHWPARAMS, GUSB2PHYCFG SUSPHY/ENBLSLPM off, GUSB3PIPECTL bit 17 off, DCFG high speed), 264/265 empty.
- The card entries `xnu-usb0`, `xnu-usb2` and `xnu-usb3` run on `xnu-data`'s arguments plus `s9gpustop=0`. Without the display arguments SpringBoard crash-loops (`brk`) and ReportCrash's stackshots panic in `kern_stackshot.c` or stop the phone outright (`m5-usb2a` stopped ~40 s in; `m5-usb2b`, the same build, ran 150 s). `xnu-data`'s own `s9gpu=7` without `s9gpustop=0` ends the run 5 s after the GPU probe (`m5-usb3a`).

**Stage 2, verified (`m5-usb2a`, `m5-usb2b`):** the group's S2CR went from 0x1 to 0x2c (bank 44, SCTLR 0x27, translation on with the identity table); the QUSB2 PHY went 0x23 → 0x22 and its PLL is ready (status 0x17) with UEFI's tuning; GENERAL_CFG 0x4 → 0xd (UTMI clock); GSNPSID 0x5533300a through the Apple window. No SMMU fault.

**Stage 3, first runs (`m5-usb3a`, `m5-usb3b`):** AppleUSBXDCI loads (0), the classes register (0), `AppleUSBXDCI::start` returns true on the `usb-drd0` nub, and the boot runs its full 300 s with no fault. But the controller never went on the bus: no `controllerReset` or power-on hook call, DCTL RUN_STOP 0, DEVTEN 0, no interrupts, and nothing new on the Mac. configd and lockdownd run. The power state request right after `start` answered 8 (IOPMNotYetInitialized); the driver now repeats it every 2 s until it's taken (`m5-usb3c`).

**Stage 3, the cable and the description (`m5-usb3c`..`m5-usb3e`):**
- **`m5-usb3c`/`m5-usb3d`:** the retry kept answering 8. Nothing in IOUSBDeviceFamily or AppleUSBXDCI calls `PMinit` on 21H461, so power isn't how this kernel reports a cable.
- **How T8011 reports a cable:** its transport's message 0xe3ff8100 reaches T8011's slot 267, which calls vtable slot 204 for a host cable and 205 otherwise. These are IOUSBDeviceController's gated cable handlers, with no arguments; the body checks +0x148 (the device configuration) and then +0x160 (the interface drivers). `Sdm845Dwc3Xdci::cable` calls them (`XDCI_CABLE_CONNECT`/`_DISCONNECT`).
- **The family's own log:** `IOUSBDeviceController-debug=0x40000008` (bit 3 logs, bit 30 sends it through IOLog rather than os_log).
- **`m5-usb3e`:** after `publish`, slot 204 logs "cable connected, but don't have device configuration yet". The family waits for configd's USBDeviceConfiguration plugin to set the description. The plugin does that once lockdownd pings it ("Pinged configd, USB is now enabled.").
- **Why lockdownd never pings, from the kept Data volume's `/private/var/logs/lockdownd.log`** (a copy of #32 attached read-only on the Mac; `log show` can't read the tracev3 files):
  - Every boot since the first (135 starts) ends at `_load_product_type: old school Certs` / `dirtied by changing -UseRaptorCerts`.
  - In lockdownd's code, `lockstart_local` goes from there to `extract_cesm_certificate`, then `create_cesm_context`, then FairPlay's `FairPlayInitContext`, a MIG call to fairplayd.A2. It logs any error, and an error is survivable; but no error is ever logged, so the call never returns.
  - The exec log shows why: fairplayd.A2 exits with status 0 within seconds of each start, and launchd respawns it forever (KeepAlive). Its queue stays unanswered, so lockdownd never gets past `lockstart_local` to `notify_configd` (main's next calls), nor to its own sockets.
  - `bringup_stuff_ok`, which skips FairPlay, is set only when the ProductType contains "iFPGA". FairPlayIOKit can't be prelinked either: it holds a pointer into the middle of kernel `__text` (0xfffffff0077a65a2), likely obfuscation, which the native kernel can't bind.
  - `disabled.plist` on the kept volume doesn't help: launchd has rewritten it with only iOS's defaults (liveactivitiesd, which the seed disables, runs in `m5-usb3e`).
- **The fix: fairplayd.A2 runs as a stand-in.**
  - `patches/xnu/s9-deny-exec.patch` ports UniXNU's macOS deny-exec and exec-stand-in to xnu-10063 (`deny-exec=PATH[,...]`, default none; `exec-stand-in=`, default `/private/var/ngpu/bin/unixnu-absentd`).
  - The stand-in is `package/absentd-ios.c`: UniXNU's absentd with plain Mach, because the iOS SDK withholds `xpc_connection_create_mach_service`. It checks in the job's services and destroys every message, so a MIG client gets MIG_SERVER_DIED at once.
  - `scripts/build-absentd-ios.py` builds it into `out/absentd/` (arm64, ad hoc, 4K pages; CDHash `3a24ea5d…`). It also writes `out/absentd/owner-trust.bundle`, which is `UniXNU/build/adreno-metal-plugin/owner-trust.bundle` plus one module with that CDHash; the payload is now built with this bundle.
  - It's installed on #32 as `ngpu/bin/unixnu-absentd` (uid 501, mode 0755). The procedure:
    1. Check that #32's SHA-256 matches the `m5-usb3e` copy.
    2. Clone the copy, add the file (`hdiutil attach -owners off`), and diff the clone against the copy in 4 KiB blocks: 313 blocks in 24 runs, all inside the container.
    3. `dd` those blocks onto `/dev/block/sda32` from Lineage, then check that #32's hash matches the new image (`out/data-copy/m5-usb3f-sda32.img`).
  - `xnu-usb3` adds `deny-exec=/usr/sbin/fairplayd.A2`.
- **What it took, run by run (`m5-usb3f`..`m5-usb3o`):**
  - **`m5-usb3f`/`g`/`h`:** the swap happened every time, but each start ended with xpcproxy's status 78 (EX_CONFIG): the stand-in's exec had failed. On the way, absentd stopped relying on `XPC_SERVICE_NAME`, which xpcproxy doesn't set on iPadOS 17; it now finds its job as the LaunchDaemons plist whose program has its `argv[0]`'s file name. Its exit status names the failing step: 78 no argv[0], 77 the directory, 76 no job, 75 no services.
  - **`m5-usb3i`/`j`:** the patch logs it: EPERM from `mac_vnode_check_exec`. Signing with `com.apple.private.security.no-container` (`m5-usb3k`) didn't change that; that check runs before the signature is loaded.
  - **`m5-usb3l`:** with `deny-exec=` set, `mac_vnode_check_exec` names the refusing policy: "policy Sandbox refuses exec of unixnu-absentd". The platform sandbox refuses any exec from the Data volume. It now waives Sandbox's refusal for the stand-in image only (`image_params.ip_s9_stand_in`, set by the swap).
  - **`m5-usb3m`:** the stand-in ran (`exec: pid 80 unixnu-absentd`), then AMFI killed it: "Launch Constraint Violation ... launch type 1", with its trust entry at category 0. `build-absentd-ios.py` now gives the entry category 1, as fairplayd.A2's is in the IPSW module.
  - **`m5-usb3n`:** category 1 failed too (`c[1]p[1]m[1]e[1]`, "Constraint not matched"). No system-service category admits a binary on the Data volume, so `mac_proc_check_launch_constraints` skips the stand-in image, again that image only. xnu's global `no-lc` stays off.
- **`m5-usb3o`: the Mac enumerates the S9+ as an iPad.**
  - The stand-in starts once and stays up. lockdownd gets past FairPlay, and configd sets the description: "configuration: Apple Mobile Device", interface AppleUSBMux.
  - The family registers the function, starts the stack, and takes the first suspend. It goes to address 9, then from configuration 0 to 1. AppleUSBDeviceMux gets `kMessageInterfaceWasActivated`, and the device reaches state 4 (configured).
  - DWC3 is running from t48s (DCTL 0x80600000, DEVTEN 0x56, 4 endpoints enabled, 423 interrupts by t50s).
  - The Mac lists `iPad` vid 0x05ac pid 0x12ab at high speed (`m5-usb3o.mac-usb.txt`, from 18:00 for the rest of the run, 137 samples).
  - USB 2 works through the identity SMMU bank with no SMMU fault (FSR 0x400 throughout), so DMA coherence hasn't shown up as a problem yet.
  - One vendor request is unanswered: "kVendorRequestSelectExtendedFunction: Did not find configuration for function 3", the Mac asking for another function set.
- **The tools:**
  - `data-put.sh SRC PATH [MODE]` puts one file on #32 from the Mac. It copies #32, checks the copy's hash against the phone's, adds the file to a clone, `dd`s only the changed 4 KiB blocks, and checks the phone's hash against the clone's.
  - `patches/xnu/s9-deny-exec.patch` touches `kern_exec.c`, `imgact.h` (one field at the end of `image_params`, zeroed by both allocators), `mac_process.c` and `mac_vfs.c`.

### Stages 4 and 5: pairing and idevicesyslog (2026-11-19, `m5-pair1`..`m5-pair3`)

- **The Mac's side:** `brew install libimobiledevice` (1.4.0). `pair-watch.sh out/logs/<name>` waits for usbmuxd to list the device, asks it to pair every 5 s until someone taps Trust, validates, logs a few `ideviceinfo` keys and runs `idevicesyslog` into `<name>.syslog.txt` for `SYSLOG_SECONDS` (default 180). It masks the UDID and every long hex string. Run it next to `usb-watch.sh` and `timed-run.sh`.
- **The card entry `xnu-usb4`** is `xnu-usb3` with `s9wdog=900` and Home pressed 40 times, 15 s apart, from 40 s after the second frame (`offline-hid-auto-home-count` now allows up to 64), then `offline-hid-done=120`. That keeps the display awake for about 10 minutes, long enough for the Trust tap.
- **`m5-pair1`:** lockdownd answered the first pair request with "Please accept the trust dialog", so it asked SpringBoard for the alert. The owner saw the lock screen for a moment, then black: nothing could wake the display.
- **`m5-pair2`:** still black throughout, with no Home press at all. **The input device hadn't attached in any run since the USB stages began (`m5-usb3a`..`m5-pair2`):** `s9hid: ... resource 0 ... meta -1`. IOHIDResource (IOHIDFamily's personality on IOResources, `IOResourceMatch` IOBSD) wasn't there within the probe's 5 s wait, and the probe never tried again. So neither Home presses nor touch reached iOS. The last runs where it worked were `m4-gpu116`..`m4-gpu134`.
- **The fix (`HidInputProbe.cpp`):** if the 5 s wait runs out, `lateResource` waits on a thread of its own (up to 10 minutes more) and then attaches the device (`native_hid_attach`). In `m5-pair3` it logged "IOHIDResource found after 0 s more". So the resource appears just after the first wait gives up, probably because the probe's own caller holds up matching on IOResources. The probe then attached the device: 40 Home presses, 264 touch reports, digitizer pair at 0 ms.
- **`m5-pair3`: paired.** The Mac listed the device at 20:22:11 (the iPad on the bus until 20:35:46). The owner tapped Trust, and at 20:24:41 `idevicepair pair` returned SUCCESS and `validate` SUCCESS. `ideviceinfo` reports ProductType iPad7,1, ProductVersion 17.7.11, BuildVersion 21H461, DeviceClass iPad, HardwareModel J120AP, ActivationState Activated, PasswordProtected false.
- **Stage 5:** `idevicesyslog` streamed 13,934 lines in 150 s (`m5-pair3.syslog.txt`, git-ignored): dasd, mobileassetd, powerd, SpringBoard, backboardd, akd and others. The phone's clock says Nov 18.
- **What pairing didn't need:** chip-id 0x8011 (so the IOPlatformUUID seed stays as it is) or a statfs fsid backport.
- **The UDID:** forty f's (MobileGestalt has nothing to build one from). libusbmuxd renames it per attach, which is what lost the pairings until `pair-sync.py` (see "Pairing" under "The debug loop over USB"). It may matter for tools that check the UDID against the hardware.
- **The Mac offers "A software update is required to connect to your iPad"** (Finder's device support). Click Not Now; libimobiledevice doesn't need it.
- **Still open:** "kVendorRequestSelectExtendedFunction: Did not find configuration for function 3" is unanswered. (The keys are wired now; see "The keys" below.)

### The keys: Power and Volume Down (2026-11-20, `m5-key1`, `m5-key2`)

- **`package/Sdm845Buttons.cpp`** (`s9buttons=1`, started from `Sdm845UfsBlock::start` next to the USB thread):
  - It reads PM8998's PON (SID 0, peripheral 0x08) RT_STS (0x10) over SPMI every 30 ms, read only, through the arbiter's observer channel. Bit 0 is KPDPWR (Power) and bit 1 RESIN (Volume Down); bit 2, the cable, reads 1 with USB in.
  - It hands each change to the HID device's buttons sink (`native_buttons_set_sink`, which NativeHidInput registers): report 2, bit 1 Power, bit 3 Volume Decrement.
  - Volume Up isn't on the PON, so it isn't wired.
- **SPMI:** the arbiter is v5 (version 0x50000000). Its channel map is at core 0x0c440000 + 0x900 (512 channels), and the observer channels at 0x0e600000 + 0x80 × channel (U-Boot's `spmi-msm.c`). The PON is channel 1 (type 0x1, subtype 0x4). The v3 layout `Sdm845Dwc3.cpp`'s `spmiRead` assumed is why `m5-ss5` found no regulator channel.
- **`m5-key2`** (`xnu-usb6`, which now has `s9buttons=1`, `s9wdog=600` and `offline-hid-done=360` for a longer hands-on window):
  - The owner pressed Power: the screen went dark, and came back on the next press.
  - The log has 5 Power presses and 1 Volume Down, each with its release. The HID device's report count went from 8 (the automatic Home presses) to 20.
  - IOMFB's `request_power_change` alternates powerstate0 and powerstate1 with the presses.

### Stage 6: USB 3, SuperSpeed (2026-11-19, `m5-ss1`..`m5-ss7`; working since `m5-ss7`)

- **The code:** `Sdm845Dwc3.cpp`, with `s9usb3=1` (lane A) or `s9usb3=2` (lane B, the flipped plug), brings up the QMP USB3/DP combo PHY at 0x088e8000 (`qmpInit`). If PHYSTATUS clears, it keeps the PIPE clock and sets DCFG to SuperSpeed. Otherwise it falls back to the UTMI clock and USB 2, as before.
  - The every-2-s line now has GDBGLTSSM and GUSB3PIPECTL too.
  - Card entry `xnu-usb6` is `xnu-usb3` plus `s9usb3=2`. It's hands-off, and the pairing from `m5-pair3` still holds.
- **The PHY table:** `package/QcomQmpUsb3Sdm845.h`, made by `scripts/gen-qmp-usb3-dt.py` from Lineage's own device tree (`/proc/device-tree/soc/ssphy@88e8000/qcom,qmp-phy-init-seq`, read as root).
  - It has 109 writes. The register map beside it gives PCS status 0x1d74, power down 0x1c04, reset 0x1c00, start 0x1c08, DP_COM 0x0-0x1c and the PCS misc clamp 0x1a0c.
  - the Linux PC (and its Linux tree) wasn't reachable that day, and U-Boot's `phy-qcom-qmp-combo.c` has no SDM845 tables.
- **The plug:** Lineage's dmesg shows "USB DP QMP PHY: Update TYPEC CTRL(3)", which is SW_PORTSELECT_MUX plus SW_PORTSELECT, so lane B for the cable as it was plugged on 2026-11-19. UEFI leaves 3 there too.
- **The supplies are on:** the PHY's core-supply is the UFS PHY's vdda-pll (phandle 0x38, 1.2 V), and its vdd is the QUSB2 PHY's (0x41). The GCC branches (aux, com aux, pipe, clkref, cfg_ahb2phy) all read as on.
- **`m5-ss1`:** with Linux's order (GCC BCRs 0x50000 and 0x50008, DP_COM setup with mode USB3+DP, then the table, then the start), PHYSTATUS stayed set (PCS status 0x68). The driver fell back to USB 2. Everything else still worked at high speed: the pairing held, and `idevicesyslog` streamed 37,434 lines in 90 s.
- **`m5-ss2`, what UEFI leaves:**
  - 108 of the 109 table registers already match; only 0x1dd8 differs (0xcc where the table has 0xba).
  - The PLL is locked: C_READY_STATUS 1, CMN_STATUS 0xa3, RESET_SM 0x38. But PHYSTATUS is set (0xa6), the mode is USB3 only, and the clamp (0x1a0c) is on.
  - After my sequence, C_READY is 0, CMN 0x81 and RESET_SM 0xc8, and they stay that way for the whole run. SYSCLK_DET_COMP_STATUS is 0 in both states.
- **`m5-ss3`, a ladder from gentlest up:**
  - step 0: only release the clamp and pulse the PCS reset;
  - step 1: mode USB3 only, with the table, and no block reset;
  - step 2: as step 1, after the GCC block resets;
  - step 3: Linux's sequence.
  - Every step ends the same way: C_READY 0, RESET_SM 0xc8, PHYSTATUS set. **So any restart of the SerDes loses UEFI's PLL lock, and it never re-locks.** That points to the PLL's reference clock or analog supply, or to something UEFI sets outside the table, rather than to the order of the writes.
- **Next ideas:**
  - Read Qualcomm's UsbConfigDxe, the binary in the UEFI build, for its SS PHY bring-up. Look for writes outside the table: the DP PHY's PD_CTL (0x2a18 is in Lineage's register map), TCSR, GCC, or an RPMh vote for the reference clock.
  - Or compare with Linux's sdm845 path on the Linux PC once it's reachable.
  - **Don't read `/sys/kernel/debug/clk/clk_summary` on Lineage:** it rebooted the phone (2026-11-19, no pstore record). Lineage has no `/dev/mem` (`CONFIG_DEVMEM` is off).
- **Ghidra on UEFI's UsbConfigDxe** (extracted from `uefi-s9plus/out/Mu-star2qlte-debug-dsdt.img`: the boot image's gzip FD, then the LZMA volume; imported into the ReVa project as `/UsbConfigDxe.efi`):
  - `InitSSUSBPhy` (0xb3f4) gates the pipe clock (0x10f054), pulses GCC_USB3_PHY_PRIM_BCR (0x50000) and GCC_USB3PHY_PHY_PRIM_BCR (0x50004, not 0x50008), and ungates it.
  - 0xe0b8 then writes a 115-entry address/value table from a config lookup, not from the binary. Then it writes the Type-C select (0x10), DP_COM SW_RESET 0, PCS SW_RESET 0 and START 3, and polls PHYSTATUS for up to 10 ms.
  - It never writes DP_COM mode, power or reset override.
  - It holds NPA votes on `/pmic/client/usb_ss1` (or `usb_ss3` without a PMI8998) and `/icb/arbiter` `usb_ss1_bus`.
  - The `no_refgen_bypass` setting belongs to the QUSB2 (USB 2) PHY's init (0xdb0c), not to QMP.
- **`m5-ss4`:** REFGEN (0x0ff1000) is partly off as UEFI leaves it (BIAS_EN 0x4, BG_CTRL 0x1).
  - Each step failed: UEFI's order alone, then with REFGEN switched on (BIAS_EN 7, BG_CTRL bits 2:1 = 3; reads back 0x7 and 0x7), then with the PCS's REFGEN request off. C_READY stayed 0 every time.
  - In UEFI's order RESET_SM stays 0: the PCS power-down write that Lineage's register map adds isn't there, so the SerDes never started. That makes step 0 uninformative, but steps 1–2 rule out REFGEN.
  - The pipe CBCR then reads 0x80000001 (CLK_OFF).
- **Left:** what UEFI holds and drops at ExitBootServices: the `usb_ss1` PMIC vote, which sets the mode of the PHY's LDOs (probably L1 and L26, high-power mode) through RPMh. The UFS and USB 2 PHYs keep running on the same LDOs, which fits low-power mode better than off.
  - Testing it needs an apps-RSC TCS writer to vote `ldoa1`/`ldoa26` to high-power mode (addresses from cmd-db, which `Sdm845GpuProbe.cpp` already parses).
  - Reading the LDOs' state over SPMI first (PM8998 behind arbiter v3) would confirm it before any vote.
- **`m5-ss5` (`s9usbvote=1`): the supplies aren't the cause either.** Lineage's device tree names the PHY's supplies: vdd = PM8998 L5 (0.8 V, also the QUSB2 PHY's vdd) and core = L26 (1.2 V, also the UFS PHY's vdda-pll).
  - **RPMh works from XNU now.** `rpmhSend` in `Sdm845Dwc3.cpp` sends one command through the apps RSC's DRV 2 (0x179e0000, TCS block +0xd00, TCS 0, active/AMC), following U-Boot's `rpmh-rsc.c`; `cmdDbAddr` finds a resource in cmd-db. Reads and writes both completed.
  - Before the vote, the VRM mode of `ldoa5` (0x40e00) and `ldoa26` (0x42200) already read 0x80000007: high-power mode (PMIC4 LDO 7). The vote of 7 changed nothing, and the PLL still didn't lock (C_READY 0, RESET_SM 0xc8). So UEFI's `usb_ss1` vote wasn't what kept it locking.
  - The SPMI read (`spmiRead`, arbiter v3) found no channel for SID 1 peripherals 0x44/0x59 in the first 128 entries of core + 0x800. The map is laid out differently than assumed, or is longer, so the PMIC registers are still unread.
- **Left to try:**
  - A full register image of the PHY (SerDes, both TX/RX lanes, PCS, PCS misc, DP_COM, DP PHY) as UEFI leaves it, then the same after the bring-up, and a diff of the two. That catches the six registers UEFI's 115-entry table has beyond Lineage's 109, and anything else UEFI sets.
  - The reference clock path: SYSCLK_DET reads 0 in every state, including UEFI's locked one.
  - Comparing with Linux's sdm845 code on the Linux PC once it's reachable.
- **`m5-ss6`, the register image:**
  - The PHY's registers were snapshotted as UEFI leaves them and diffed after the bring-up: DP_COM 0x0-0x3c and the whole USB side 0x1000-0x1ffc, one byte each. The DP side isn't read, since it may be unclocked.
  - Step 1 then wrote UEFI's whole image back after the block reset. It still didn't lock.
  - After that, only status registers and the PCS misc CLAMP_ENABLE (0x1a0c; it repeats every 0x20 up to 0x1bec) differed: UEFI 1, mine 0.
  - UEFI's extra registers beyond Lineage's table turned out to be on TX/RX lane A (0x1234..0x1304, 0x1400..0x15d0), and they don't matter.
- **The cause:** CLAMP_ENABLE is Linux's CLAMP_EN of an active-low clamp (`clamp_n`). `qmp_combo_disable_autonomous_mode` sets it for normal operation, and the suspend path clears it. Every bring-up here wrote 0 (on the downstream driver's reading), which held the PHY's I/O clamped, so the SerDes PLL could never lock. Writing 1 fixes it.
- **`m5-ss7`: SuperSpeed.**
  - PHYSTATUS cleared 1.2 ms after the start, with C_READY 1, CMN 0xa3 and RESET_SM 0x38, the same as UEFI's locked state. The pipe CBCR runs (0x1), and the controller keeps the PIPE clock.
  - controllerReset leaves DCFG 0x80804 (SuperSpeed). At t60s: DSTS 0x8255d4 (speed 4, SuperSpeed), GDBGLTSSM 0x40008042 (link state U0), DCTL running, 433 interrupts, and SMMU FSR 0x400 with no fault.
  - The Mac listed `iPad` vid 0x05ac pid 0x12ab at speed 3 (SuperSpeed) on the port where Lineage shows up (00242000), from 22:12:51 to 22:17:20.
  - The pairing from `m5-pair3` held with no tap, and `idevicesyslog` streamed 47,747 lines in 90 s (`m5-ss1` at high speed: 37,434).
- **Use:** card entry `xnu-usb6` (`s9usb3=2 s9usbvote=1`). `s9usbvote` isn't needed, since the LDOs are already in high-power mode, and can go.
- **The lane:** `s9usb3=2` is lane B, for the cable as plugged on 2026-11-19. A flipped plug needs `s9usb3=1`, or orientation from the MAX77705 (I2C 0x25, register 0x0a bits 7:6); there's no automatic detection yet.
- **Leftover diagnostics in `qmpInit`** (the image diff, the restore step, `qmpStatus` "later" lines, the REFGEN and LDO logging) can be trimmed once USB 3 has had a few more runs.

- **What exists:** UniXNU's `docs/porting/usb.md` and QcomDwc3 (sheng pins `0dd8382`; not checked out in `unixnu-ref/sheng`). `QcomDwc3Xdci` subclasses Apple's `AppleUSBXDCI` and supplies the register window, interrupt, power and PHYs. Sheng runs it only on iPadOS 27 and macOS: its 17.7.11 override has no USB, so this board would be the first on 21H461.
- **This phone already has most of the hardware side:**
  - `uefi-s9plus`'s `UsbStartDxe` sets up the port for an OS stack at ReadyToBoot: the MAX77705 D+/D- switch, SID 0x740 matched onto the SD card's S2CR, the controller started (clocks, PHYs), the VBUS override, and the QUSB2 PHY put back to driving at ExitBootServices.
  - WinPE's `ufxsynopsys` uses that state for its USB shell.
  - DWC3 base, Apple window, QSCRATCH and core IRQ (0x0a600000, +0xc000, 0x0a6f8800, INTID 165) are the same as sheng's.
  - What differs: QUSB2 at 0x088e2000 instead of eUSB2 + repeater; QMP v3 and no retimer; SID 0x740 instead of 0x40; no UCSI (the MAX77705 has the cable, so the device role is the default); different GCC offsets (GDSC 0xf004, BCR 0xf000, master 0xf00c).
  - So the plan is to inherit UEFI's state, run USB 2 only at first, and drop the rails, repeater, retimer, eUSB2, QMP and UCSI code.
- **The ABI:**
  - 21H461 is a legacy merged arm64 kernelcache (no filesets, no chained fixups, no PAC), so `gen-usb27-abi.py` and `kc_image`'s fixups don't apply as is.
  - `AppleUSBXDCI` is 0x2440 bytes (24A446: 0x2650). Apple's A10X subclass `AppleT8011USBXDCI` is 0x2478 and is the template: its overrides are the slots ours must supply.
  - Its vtable is at 0xfffffff006ef3710 with 267 slots (IOUSBDeviceController: 169). The pure-virtual SoC hooks are slots 179, 255–258, 264 and 265.
  - AppleT8011USBXDCI's vtable (0xfffffff006ef4990) fills those and also overrides 0, 1, 7, 14, 86, 132, 190, 196, 197, 213, 214 and 244.
  - **From Ghidra (T8011's decompiled overrides):**
    - The register map is at +0x230 and its VA at +0x238 (sheng on 24A446: +0x448/+0x450). The parameter block is +0x2410..+0x241c; T8011 writes {4, 750, 16, 3}, and +0x2414 is GCTL's PWRDNSCALE.
    - Hooks: 179 = keep configurations (ours false), 255 = transport active (ours true), 256/257 = power on/off (ours: the VBUS override), 258 = parameters, 264/265 = empty.
    - Slot 197 is the connection-done handler. Its GUSB2PHYCFG and GUSB3PIPECTL fixups match sheng's CONTROLLER_RESET.
    - The headless Ghidra project, the script and the decompiled output are described in `usb-scope.md` (session notes).
  - The 17.7.11 profile prelinks no USB kexts, so the board's `[kernel.prelink]` roots must add IOUSBDeviceFamily, AppleUSBXDCI and AppleUSBDeviceMux.
- **Pairing** (planned; in the end it needed neither of the first two, see "Stages 4 and 5" above):
  - chip-id 0x8011 and board-id 12 come from the profile. But `board.toml [payload.adt] chip_id = "845"` (the IOPlatformUUID seed) overrides chip-id, and has to become 0x8011 with the seed moved elsewhere.
  - `native-union-statfs-fsid` exists only for xnu-12377 and needs a backport, since we union SystemOS.
  - `aks-sls=3` is already set.
  - The Trust tap is one finger tap (touch works since `m4-touch9`). The pair record then stays on the kept Data volume.
- **Main risk: DMA coherence.**
  - `AppleUSBXDCI` does no cache maintenance.
  - Downstream runs this USB as a non-coherent master (`qcom,smmu-s1-bypass`, no `dma-coherent`).
  - Try in order: a stage-1 bank of its own with write-back inner-shareable attributes (as `dpuSetup` does for MDP); then marking the controller's event and TRB memory uncached.
- **What it buys:** live syslog (kernel and userland), crash reports, AFC file access.
- **What it doesn't:**
  - Kernel and payload changes still need a new payload and a power cycle, and a panic still ends the stream.
  - Xcode, debugserver and Instruments almost certainly won't work: iOS 17's personalized Developer Disk Image needs Apple's signature for this device.
- **Effort:** about 6.5–10 working days and 11–18 hands-off runs, plus the one Trust tap:
  - 0: read-only probe;
  - 1: ABI;
  - 2: SDM845 bring-up, USB 2;
  - 3: kext load, enumeration on the Mac;
  - 4: pairing;
  - 5: `idevicesyslog`;
  - 6: USB 3, which is required.
- **USB 3 (stage 6):**
  - `UniXNU-star2qlte/scripts/gen-qmp-usb3-table-sdm845.py` generates the QMP v3 table from Linux's `phy-qcom-qmp-combo.c` (103 writes; PCS status at +0x1d74). The GCC pipe gate is 0xf054.
  - There's no retimer.
  - The orientation comes from the MAX77705's USB-C block (I2C 0x25 on the GENI at 0xa98000, register 0x0a bits 7:6). The alternative is to try one lane and flip if the link doesn't train.
- **First stage to try (0):** `s9usbprobe=1`. It is read only: it logs what UEFI left after ExitBootServices:
  - the GCC GDSC and branches;
  - QUSB2 `PWR_CTRL1`;
  - the DWC3 registers GSNPSID, GCTL, DCTL (still running?), DSTS and GEVNTADR (where UEFI's event buffer is);
  - QSCRATCH;
  - SID 0x740's SMR/S2CR and its context bank.
  
  That decides how much of stage 2 is needed.
- **The cheaper fallback (about 1 day, 1–2 runs):** `s9datalog` only copies the 64 KiB pmsg ring to #32, so it loses what the ring lost.
  - Instead: tee the console into a linear 8–15 MiB buffer, and have `ufsLogFlush` append only the new blocks every 2 s (sheng's `package/BootLog.c` does this with the msgbuf; `msgbuf=1048576` is XNU's max).
  - That gives the whole kernel log, but still read from Lineage.
  - Userland's persisted unified log might also be read from a copy of #32 on the Mac (`log show`; unverified).
- **Recommendation:** the fallback first, since it also captures the USB stages' own logs whole; then USB stages 0–5.

## The debug loop over USB (2026-11-20, `dev1`..`dev5`)

A root shell on the running iOS from the Mac, plus every run's crash reports and (when paired) its syslog, with no dd copy of #32 and no reboot.

- **Use (card entry `xnu-dev`, hands-off):** `USB=1 ENTRY=xnu-dev ./timed-run.sh <name>`. Besides the usual logs it writes:
  - `<name>.shell.txt`: `dev-probe.sh` run on the phone as soon as the shell answers (processes, mounts, pair records, lockdownd's Trust lines, crash reports, `s9devd.log`); `SHELL_SCRIPT=<file>` runs another script instead, and a file under `experiments/` runs step by step into `<name>.script.txt` ("Experiments" below).
  - `<name>.crash/`: this boot's crash reports, copied over the shell every 30 s by `dev-pull.sh` (no pairing needed), plus `idevicecrashreport`'s copies when paired. Masked like the syslog.
  - `<name>.syslog.txt` (idevicesyslog) and `<name>.pair.txt` (`pair-watch.sh`): only when the Mac is paired (see "Pairing" below).
  - `<name>.mac-usb.txt` (`usb-watch.sh`).
- **The shell, while iOS runs:** `./dev-ssh.sh` (interactive root bash), `./dev-ssh.sh 'cmd'` (output and status come back), `./dev-ssh.sh 'cat /path' > file`, `./dev-ssh.sh 'cat > /path' < file`, `./dev-ssh.sh 'cd /var && tar cf - mobile/Library/Logs' | tar xf -`. `WAIT=600 ./dev-ssh.sh true` waits for it to come up. It runs `iproxy 2222:22` on the Mac (left running) and logs in with `out/devroot/ssh/id_ed25519`. usbmux reaches the device's loopback without a pairing, so the shell works with no Trust tap. `scp -O -P 2222 -i out/devroot/ssh/id_ed25519 ...` works too (there is no sftp-server). s9devd is an early boot job (`dev2`: pid 79, dropbear 1 s later), so the shell answers as soon as usbmuxd lists the device (`dev2`: first login 27 s after s9devd started, ~2 min after the phone left Lineage).
- **What runs on the phone** (`/private/var/s9dev` on #32, ~4.6 MB, from `UniXNU-star2qlte/scripts/build-devroot-ios.py out/absentd/owner-trust.bundle out/devroot`):
  - bash 5.3 (also `sh`), coreutils 9.11 (one multicall binary and its symlinks), grep 3.12, sed 4.9, findutils 4.10.0, tar 1.35, dropbear 2026.94 (`dropbear`, `dropbearkey`, `scp`), and `s9devd` (`package/s9devd-ios.c`). All built from source, arm64 (not arm64e) for iOS 17 with Xcode's iPhoneOS SDK, following jprx/darwin-vm's `sysroot/ios_compile.sh` (MIT licence; their prebuilt tarball isn't used). Sources are pinned by SHA-256.
  - Each Mach-O is signed ad hoc with 4K pages and `no-container`/`no-sandbox`, and `out/devroot/owner-trust.bundle` is absentd's bundle plus one module with their 12 CDHashes. **The payload must carry that bundle:** `./unixnu build payload --owner-trust-cache ../unixnu-s9plus/out/devroot/owner-trust.bundle --gpu-addon build/s9-gpu-addon.bin --data-ramdisk ../unixnu-s9plus/out/data/data-1g.img -D ../unixnu-s9plus/UniXNU-star2qlte`. A rebuild changes the CDHashes, so rebuild the payload and re-run `data-put.sh out/devroot/root s9dev` together.
  - dropbear is patched (in the build script): every login gets our bash (root's `/bin/sh` doesn't exist on iOS, and there's no `/etc/shells`); the authorized_keys ownership check is off (files put from the Mac are uid 501); root's PATH starts with `/private/var/s9dev/bin`. It listens on 127.0.0.1:22 only and takes keys only (`-s`), from `/private/var/s9dev/etc/authorized_keys`. Its host key is made on the phone at the first start. `s9devd` restarts it 5 s after any exit and logs to `/private/var/s9dev/log/s9devd.log` and syslog.
- **How it starts (kernel, `patches/xnu/s9-exec-dev.patch` on top of `s9-deny-exec.patch`):**
  - A `deny-exec=` entry may be `PATH=STAND-IN`. `xnu-dev` has `deny-exec=/usr/sbin/fairplayd.A2,/usr/libexec/mtmergeprops=/var/s9dev/bin/s9devd`: `mtmergeprops` is a root launchd job with no Mach services, which iOS runs once at boot (RunAtLoad; it normally exits 0 at once), so s9devd takes its place and stays. Other entries are untouched, and with no s9devd on #32 the exec fails with EPERM and nothing else changes.
  - `exec-waive=/private/var/s9dev/` gives every image under that prefix the stand-in's two waivers (Sandbox's exec refusal and launch constraints) without the log lines (`ip_s9_stand_in` 2), so the shell's commands run. The trust cache still decides whether each image may run at all.
  - `xnu-dev` is `xnu-full`'s display plus USB at SuperSpeed (lane B), the keys, absentd, `s9wdog=900`, and Home every 15 s for 10 minutes. Its command line is 1020 bytes, at XNU's and DarwinBoot's 1024-byte limit (with the NUL), so `s9frame` was dropped and the stand-in path is written via `/var`. Any argument added means dropping another.
- **Runs:**
  - `dev1` (old kernel, USB only): SuperSpeed and absentd as before. **I edited `timed-run.sh` mid-run and bash died at the end** (`line 79: syntax error`); the logs were pulled by hand. It ended abruptly at ~502 s (no end line, the known pattern). The Mac wasn't paired any more (below).
  - `dev2`: **the shell works.** dropbear accepted the key 26 s after it started; `uid=0(root)`, GNU tools, writes to `/var/root`, `/dev/ptmx` and a pty login (`root@s9-ios:~#`). The kernel logged the swap (`xpcproxy runs as /var/s9dev/bin/s9devd`) and the two waivers for s9devd only; 522 child execs (bash, ls, grep, ...) went through with no refusals. Full 900 s run. The probe itself failed (`bash: command not found`): dropbear gave root the system PATH, now fixed.
  - `dev3` (PATH fixed, `dev-pull.sh`, `PAIR_DELAY`): the whole loop hands-off. The probe ran as the shell came up (`dev3.shell.txt`), `scp -O` copied a file back byte for byte, and `dev-pull.sh` brought this boot's 2 crash reports (`OTAUpdate`, 28 pulls) into `dev3.crash/`. Full 900 s, no panic, the phone back in Lineage clean. The Trust prompt was cancelled again, 213 s into userland.
  - `dev4` (`xnu-usb6`, the `m5-ss7` display: native panel geometry, no Metal): the Trust prompt stayed up ("Please accept", 120 s after usbmuxd listed the device), the owner tapped it, and the next validate succeeded. **Step 1 verified:** `idevicesyslog` streamed 177,743 lines in ~7 minutes, with no unmasked 40-digit hex in them, and `idevicecrashreport` copied 346 files into `dev4.crash/`. That is every report still on the phone, since `-k` keeps them there; `dev-pull.sh` takes only this boot's.
  - `dev5` (`xnu-dev` again, to use `dev4`'s pairing): **the pairing didn't survive the reboot.** lockdownd answered the first session with `InvalidHostID`, although the Mac still has a record for the same UDID (`idevicepair hostid`), so the phone lost its side. pair-watch's request then raised the prompt, which was cancelled as before. The shell and `dev-pull.sh` worked as in `dev3`.
  - `dev6` (2026-11-20, `xnu-dev` on the kernel with "Boot speed"'s two fixes): the iPad on the Mac's USB 69 s after adb (`pair2`: 94 s) and validated 1 s later with no tap; the shell probe ran as root on the new kernel; `idevicesyslog` streamed 636,547 lines (one start, no unmasked 40-digit hex), `dev-pull.sh` brought this boot's 3 crash reports (358 files in `dev6.crash/` with `idevicecrashreport`'s); queued reads on, no driver errors; full 900 s, back in Lineage. The Home presses wake the lock screen but don't unlock it: `pair2`'s home screen came from a person's swipe (s9hid's seventh event counter, digitizer events, is 1412 there and 0 in `dev6`).
- **Pairing: fixed (2026-11-20, `pair1`, `pair2`). Neither the screen geometry nor the phone was at fault; the UDID was.** (The old notes for `dev1`..`dev5` said the prompt was cancelled on the 720 x 1380 entries and that the phone forgot the pairing. Both were wrong.)
  - **The UDID is forty f's.** MobileGestalt has no ECID, serial or MAC addresses to build one from, so lockdownd's `UniqueDeviceID` and the USB serial are `ffff...ffff`. Apple's usbmuxd files the Mac's record (`/var/db/lockdown`) under that name. libusbmuxd 2.1 (`sanitize_udid`) replaces the last 8 digits of an all-f UDID with usbmuxd's device number (`%08x`). That number is new at every attach (7 in `dev4`, 8 in `dev5`, 9 in `pair1`, 10 in `pair2`), and also when the device re-enumerates within a boot (the UDID change seen in `m5-pair1`). So `idevicepair` saved each pairing under a name no later boot used, and `validate` then found an older, unrelated record (`dev5`: InvalidHostID).
  - **The phone keeps its side.** `/private/var/root/Library/Lockdown/pair_records/<HostID>.plist` on #32 is an ordinary directory (no data-vault flag on a copy of #32; `-PairRecordProtectionClass` 4, class D). `dev4`'s record was still there after `dev5`, and `pair1` validated with it, two boots after the tap. The SystemBUID in it is the Mac's. (The probe's "Operation not permitted" there is the sandbox, not data protection.) "Failed to create escrow bag: -1" is harmless here.
  - **The cancelled prompt is Apple's usbmuxd pairing by itself.** `pair1` (`xnu-dev`, no pair request from the Mac's scripts): at attach, Apple's usbmuxd starts a session with its stale all-f record → InvalidHostID → it sends its own Pair request with a fresh HostID → lockdownd raises the prompt and answers PasswordProtected (the lock screen is up) → the notification is cancelled 0.8 s later. lockdownd then refuses every pair request on that USB connection ("Denying pair from connection 3"), and each refusal deletes that request's record. In `m5-pair3` and `dev4` the prompt stayed up because the Mac had no all-f record yet, so Apple's usbmuxd didn't try. This explains `dev1`..`dev3` and `dev5` without the geometry.
  - **The fix, on the Mac only: `pair-sync.py`.** One record is canonical: the one under the all-f name, which Apple's usbmuxd uses. `pair-sync.py` copies it, through usbmuxd's socket (`ReadPairRecord`/`SavePairRecord`, no root needed), to the name libusbmuxd uses for each listed device. `pair-sync.py adopt` makes a fresh pairing canonical. It prints HostID hashes only. `pair-watch.sh` runs it at every new UDID it sees. When it has a record to give, pair-watch validates at once instead of waiting `PAIR_DELAY`; after a fresh pairing it adopts that pairing. The canonical record is now `dev4`'s pairing (the stale all-f record it replaced, from an earlier pairing, was dropped).
  - **`pair1`** (`ENTRY=xnu-dev`, no `USB=1`, only a hashed watch of usbmuxd and lockdownd's log over the shell): the cancellation above, reproduced. Then, with the boot still running, `dev4`'s record was copied to the all-f name and to device 9's name. `idevicepair validate` returned SUCCESS with no tap. `idevicesyslog` gave 39,671 lines in 20 s, `idevicecrashreport -k` copied 349 files, and `afcclient` did a put, get (byte for byte) and rm.
  - **`pair2`** (`USB=1 ENTRY=xnu-dev`, hands-off, the third boot after the tap): pair-sync gave device 10 the record, and validate succeeded at 13:15:39, the second usbmuxd listed the device (2 min after the phone left Lineage, with no `PAIR_DELAY`). lockdownd logged no failed session, no pair request and no prompt for the whole boot. `idevicesyslog` streamed 553,135 lines into `pair2.syslog.txt` (one start, no unmasked 40-digit hex), `idevicecrashreport` copied 360 files into `pair2.crash/` (with `dev-pull.sh`'s 10 from this boot), `afcclient` did a put/get/rm mid-run, and the full 900 s ended with the phone back in Lineage.
  - **First pairing on a new Mac (or after `idevicepair unpair`):** one tap. Run `USB=1 ENTRY=xnu-dev ./timed-run.sh <name>` with no all-f record on the Mac. pair-watch then asks after `PAIR_DELAY` (120 s, about 4 minutes after the phone leaves Lineage), the prompt stays up, and after the tap it adopts the pairing. If Apple's usbmuxd already has a stale all-f record, it raises and cancels the prompt at attach as above. Copy the record of a known pairing to the all-f name first (`pair-sync.py adopt` while a device holding that record is listed), or remove the stale one.
- **AFC (step 3): works (`pair1`, `pair2`).** `afcclient` (libimobiledevice 1.4) reaches `afcd`, which serves `/var/mobile/Media` (DCIM, Downloads, Books, iTunes_Control, ...). No macFUSE or `ifuse` is needed for put, get and ls. The rest of the Data volume is still reached through the shell (`cat`, `tar`, `scp -O`).
- **Experiments: several questions per boot (2026-11-20, `exp1`, `exp2`).** `SHELL_SCRIPT=experiments/<x>.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>`. Any `SHELL_SCRIPT` under `experiments/` goes to `dev-script.sh` instead of being piped to `bash -s` (`dev-probe.sh` and `boot-probe.sh` still work as before). `./dev-script.sh experiments/<x>.sh out/logs/<name>` runs one by hand while iOS is up.
  - An experiment is a bash file sourced on the Mac once the shell answers, so it can loop and branch. `step NAME 'cmds'` (or `step NAME <<'X' ... X`) runs the commands on the phone as root, `pull NAME /path...` copies files into `<name>.pull/NAME/`, and there are `pause SECONDS` and `note TEXT`. `step` returns the remote exit status, and `$STEP_OUT` holds that step's output on the Mac. Templates: `experiments/template.sh`, `experiments/snapshot.sh` (processes and memory twice, 120 s apart; `footprint`, `zprint`, mounts, the tool list, `s9devd.log`).
  - Output: `<name>.script.txt` has each step's time after the shell answered, its output (stdout and stderr), its exit status and duration, and a summary table at the end; `<name>.script.tsv` is the table alone. `<name>.shell.txt` keeps dev-script's progress lines. The syslog, `dev-pull.sh`, `idevicecrashreport` and the pmsg/UFS logs run as usual. Text is masked like the crash reports, along with any value after a serial, ECID, chip-ID, IMEI, MAC or Wi-Fi key.
  - **Read-only by default:** each step's bash shadows the writing commands (`rm`, `mv`, `cp`, `dd`, `touch`, `mkdir`, `ln`, `chmod`, `tee`, `kill`, `launchctl`, `nvram`, `sed -i`, any `tar` but `c…f -` and `t`, ...), and a step whose text redirects to a file (any `>` outside quotes other than `/dev/null` or `>&N`) is refused on the Mac (exit 98). This guards against mistakes, not against a script that means to write (`/bin/rm`, or `awk '{print > "f"}'`, still writes). `RW=1` lifts both. Each step runs under the phone's `timeout` (`STEP_TIMEOUT`, default 120 s; exit 124 when it fires). The experiment stops at `<name>.stop`.
  - **What iOS doesn't have:** no `sysctl` and no `uptime` binary (exit 127, `exp1`). `ps` shows RSS 0 for every process (it lacks the task-port entitlement). Use `vm_stat`, `zprint`, `footprint` and `ps -o lstart=,etime= -p 1` instead. `/usr/bin` and `/usr/sbin` also have `taskinfo`, `ltop`, `spindump` and `hidutil` (not tried). **`ioreg` can't run from the shell:** AMFI kills `/usr/sbin/ioreg` at exec with a Launch Constraint Violation whose failing process is our bash (SIGKILL, `exp2`, `exp3`). `exec-waive=` covers only images under `/private/var/s9dev/`, and ioreg's constraint is on its parent. The shell sees only empty output, since the kill hides in the pipe, and each kill leaves an `ioreg-*.ips` crash report. It is the only tool the snapshots hit this way; for any tool that prints nothing, grep `<name>.xnu.txt` for `Launch Constraint`. No thermal source works from the shell yet; the kernel logs the sensors and CPU steps instead (`s9therm:` lines, "Thermals and power"). A `sysctl` built into `/private/var/s9dev` would cover `hw.*`, `vm.*` and `kern.*`.
  - `exp1` (`xnu-dev`, the first snapshot): the shell answered and all 12 steps ran, the first in 0.36 s and the second sample at +127 s, plus one pull (`s9devd.log`). Two steps exited 127 (`sysctl`, `uptime`, above). `idevicesyslog` streamed 674,608 lines, `dev-pull.sh` brought this boot's 4 crash reports, the full 900 s ran, and the phone came back to Lineage. No 16-digit hex survived the masking.
  - `exp2` (the same, with `vm_stat`, `zprint`, `footprint` and `ps -p 1` in place of sysctl): 13 steps, 12 with exit 0, finished 158 s after the shell answered. The first `ps` took 24 s (the boot's busiest moment) and `footprint -a` 10 s. vm_stat had 1,574 free pages and nothing in the compressor; footprint gave 1400 MB in total. The `ioreg` steps printed nothing (below). 767,781 syslog lines, 7 crash reports from this boot, the full 900 s, back in Lineage.
  - `exp3` (`snapshot.sh` with ioreg's raw output): `ioreg -l` gave 0 lines, and XNU's console showed AMFI killing all 3 ioreg execs (above). The other 11 steps exited 0 and the whole experiment took 139 s. `footprint -a` now shows the largest kernel categories (kernel_task 555 MB, of which IOKit 206 MB). 802,954 syslog lines, 9 crash reports from this boot (3 of them ioreg's), the full 900 s, back in Lineage. The ioreg steps were then dropped from `snapshot.sh` (not run since).
- **Ending a run (2026-11-20, `end1`).** A run no longer idles out `s9wdog=900` once its test is done.
  - **Kernel:** `wdogMain` (`Sdm845UfsProbe.cpp`, `endAsked`) checks every 2 s, from 45 s on, for `/private/var/s9dev/run/end`. It counts only when its mtime is at or after this boot's `/private/var/s9dev/run/dropbear.pid`, which s9devd's dropbear writes early in every boot, so the file left on #32 doesn't end the next boot. When it counts, the thread stops feeding as `native_wdog_stop_after` does: it logs `s9wdog: the Mac asked to end the run`, flushes the UFS log and lets the watchdog bite (~30 s; `s9reset` stays off, see "Lost logs"). Every entry with `s9wdog` has it, with no new argument, since `xnu-dev`'s command line is full. Only the kernel changed, so the devroot, its CDHashes and the owner trust bundle are as before.
  - **By hand:** `./dev-ssh.sh --end` touches the file (coreutils `touch`, over the shell).
  - **`timed-run.sh`:** with an explicit `SHELL_SCRIPT` (an experiment or any probe), `end_run` waits for that script to exit. It then touches `<name>.flush`: `dev-pull.sh` and (when streaming) `pair-watch.sh` copy the crash reports once more and answer with `<name>.flushed-dev-pull` and `<name>.flushed-pair-watch` (up to 120 s), and it runs `dev-ssh.sh --end`. The syslog keeps streaming until the reset. Both lines go into `<name>.pair.txt` (`end: ...`). `KEEP=1` keeps the full `s9wdog` window for hands-on work. With no `SHELL_SCRIPT` (the default `dev-probe.sh`), the window is kept unless `END=1`. The pmsg/UFS log, the timeline, the return to Lineage and the `/cache/uboot` cleanup are unchanged.
  - **`end1`** (`SHELL_SCRIPT=experiments/snapshot.sh USB=1 ENTRY=xnu-dev`, hands-off): the shell answered and 11 steps ran (the last 134 s after the shell answered). The end request reached the phone 3 min 38 s after it left adb. The kernel logged it and stopped feeding at 185 s of `s9wdog` time, and the reset came 244 s after ExitBootServices (was ~930 s). The whole `timed-run.sh` took **6 min 08 s** (was ~16 min), with the phone back in Lineage 282 s after adb. All the logs came back: 394,052 syslog lines (one start, no unmasked 40-digit hex), 11 crash reports from this boot over the shell (374 files with `idevicecrashreport`'s), the linear UFS log (`end1.xnu.txt`, 214 KB), and `/cache/uboot` was clean, with no panic.
  - An experiment that wants to end sooner or later than its last step can't yet say so itself; it ends when `dev-script.sh` returns.
  - **Fixed 2026-11-21 (`stuck1`):** the run after a run that ended early ended at 46 s. At the first checks (45 s), this boot's dropbear hadn't started, so `run/dropbear.pid` was still the last boot's, older than the last run's own `run/end`. `endAsked` now remembers an `end` file that is already there at its first check, logs `s9wdog: ... is from an earlier run`, and counts it only once its mtime changes. The Mac can't touch it before that, since the shell isn't up yet. Seen working in `stuck2`.

## Boot speed (2026-11-20, `boot1`..`boot3`)

**The 190 s shared-cache read in "Next" was stale.** It was `m3-root8`'s number: one CPU, `IODelay` polling, the write-combined copy. With eight cores, `s9cpufreq=99`, `s9ufsspin` and `s9ufscache`, the whole read took about 30 s (`boot1`), and the phone reached the Mac's USB about 95 s after leaving adb (`pair2`). A 16-minute `xnu-dev` run was mostly its fixed `s9wdog=900` window, not boot; a run with a `SHELL_SCRIPT` now ends when the script is done ("Ending a run", `end1`: 6 minutes).

- **How to measure (hands-off, ~6.5 minutes):** `SHELL_SCRIPT=$PWD/boot-probe.sh USB=1 ENTRY=xnu-boot ./timed-run.sh <name>`, then `python3 -I boot-timeline.py out/logs/<name>.xnu.txt`.
  - `xnu-boot` is `xnu-dev` with `s9ufsperf=2` and `s9wdog=300`; `s9buttons=1` is dropped to stay under the 1024-byte command line.
  - `s9ufsperf=2` logs UFS counters every 2 s for the first 120 s, stamped with XNU's uptime. That uptime counts from the phone's reset: ExitBootServices is at about 27.7 s. The counters: reads by size, commands, KiB/s, device and copy time, and "held" (the summed time reads spent in the driver, as a share of the wall time). It also logs the code-signature cache's counters (`cs4k`: MiB read, read and hash time summed over its workers, wall time) and the queued-read counts.
  - `boot-probe.sh` lists every process's start time over the shell, as the shell answers and 60 s later.
  - `xnu-boot-serial` (`s9ufsperf=3`) is the old behaviour (one signature thread, no queue), for comparison. `xnu-boot-hash` adds `s9ufshash=2` (below).
- **Where the time went (`boot1`, before):** the cache read was CPU-bound, not UFS-bound.
  - From 36 to 64 s of uptime, dyld's shared cache came in at about 85 MB/s with the driver busy only ~30% of the time. In the first 2 s window after the root mounts, the same driver did 265 MB/s at 92% busy.
  - The serial work is UniXNU's `native-4k-signature-hash-cache.patch`. At F_ADDFILESIGS, `cs_native4k_prepare` reads each 16K-signed file whole in 1 MiB `vn_rdwr` chunks, checks every 16K block against the signed hash and derives the 4K page hashes, all on launchd's one thread. For the 54 subcaches that is 3141 MiB.
  - Samples of pid 1 from `pair2`'s `s9stuck` lines, symbolized with the unstripped XNU (`tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf`, `xcrun nm`, no slide for XNU's own text): ~37% in `Sdm845UfsBlock` (polling and the bounce copy), ~32% hashing under `ubc_cs_blob_add`, ~8% APFS's seal check on each read, ~7% decompression.
  - After launchd, userland (66–106 s) was almost all 4 KiB single-block reads, ~9,000 a second at 77 µs of device time each, with the driver 80–86% busy. That phase waited on per-command latency, one command at a time.
- **Fix 1: the signature read in parallel** (`patches/xnu/s9-cs-native4k-parallel.patch`, last in the board's series).
  - A file of 8 MiB or more is read and checked by up to `cs_native4k_workers` (6) threads, the caller's among them. Each takes the next 1 MiB chunk from a shared counter, so the disk still sees the reads in order.
  - The checks are the same: each 16K block is compared with its signed hash before its 4K hashes are written, workers write disjoint slots, and nothing is published until every worker has finished and none failed.
  - `boot2`: the 3141 MiB took 11.0 s of wall time (55.8 s of read time and 8.2 s of hashing, summed over the workers), against about 30 s before. The read is now UFS-bound at about 285 MB/s.
- **Fix 2: queued reads** (`Sdm845UfsProbe.cpp`, `queuedRead`; on unless `s9ufsq=0` or `s9ufsperf=3`, and needs `s9ufscache=1`).
  - Slots 1–7 of the request list each get their own UCD and 64 KiB of data, in the reserved DMA MiB after slot 0's 136 KiB (up to 612 KiB). The cacheable data alias now covers them too.
  - A read of up to 16 blocks takes a free slot and runs without the driver's lock, on LUN 0 outside the Data partition and on the Data partition itself. It polls only its own doorbell bit and OCS, and any failure stops the driver as before. Larger reads, writes, SYNCHRONIZE CACHE and the UFS log stay on slot 0 under the lock, unchanged; slot 0 now checks only its own doorbell bit before it submits.
  - `boot3`: 319,403 queued reads (42,956 on Data), 60 waits for a free slot, no errors. The burst after launchd reached 138 MB/s (27,000 reads a second, held 288%, so several reads ran at once), and the heavy I/O was over by ~67 s instead of ~75 s.
- **Correctness (`boot3`, `xnu-boot-hash`):** `s9ufshash=2` finds `dtbo`, `boot` and `recovery` by IOMedia name (`/dev/rdisk1s19`..`21` this boot: the disk numbers move) and hashes them in 16 KiB reads from three threads at once, through the queued slots, during the boot.
  - All three SHA-256s match Lineage's `sha256sum` of `sda19`–`sda21` from the same cycle (`out/logs/boot3.lineage.txt`). That is 141 MiB in about 1 s per partition, against 17 MB/s in `m3-ufshash1`.
  - The sealed system volume also checks every read from #30/#31, and no APFS, seal or code-signing error was logged in `boot2` or `boot3`. (The one syslog line that mentions code signing is containermanagerd's harmless "Could not remove advance copies of code sign data".)
- **The timeline** (seconds of uptime, from the reset; events to the next 2 s perf line; "after adb" is on the Mac's clock from when the phone left adb, so it includes Lineage's shutdown):

| | `boot1` (before) | `boot2` (+ parallel signatures) | `boot3` (+ queued reads) |
|---|---|---|---|
| ExitBootServices (firmware, rEFInd, UniXNU's menu, loading) | 27.6 | 27.8 | 27.6 |
| launchd exec | 36.2 | 36.4 | 37.3 |
| shared cache mapped, launchd's hello | 66.2 | 44.4 | 43.3 |
| SpringBoard exec | 68.2 | 48.4 | 45.4 |
| s9devd (the shell) exec | 70.2 | 48.4 | 47.4 |
| half of the boot's processes started (from `ps`) | ~82 | ~64 | ~57 |
| 90% of them started | ~101 | ~91 | ~86 |
| boot reads done (last 2 s above 5 MiB/s) | 106 | 94 | 93 |
| the iPad on the Mac's USB, after adb | 98 s | 78 s | 65 s |

  (`pair2`, the last `xnu-dev` run before this, had the iPad on USB 94 s after adb.) The shell answers within a few seconds of USB.
- **Side finding:** in `boot1` backboardd crashed (SIGSEGV) and SpringBoard was killed at ~97 s, then both restarted. The kernel had just logged a GPU fault (`s9gpu: ... first error interrupt 0x200 ... cb1 fsr 0x80000402`, one recovery hang). This is the GPU, not the boot path. `boot2` and `boot3` had no such crash.
- **What's left in the boot** (`boot3`):
  - Firmware takes 27.6 s: ABL about 6 s, UEFI to rEFInd about 12 s, rEFInd's wait about 3 s, UniXNU's menu timeout 2 s, about 3 s loading 72 MB from the card, and about 1 s of DarwinBoot printing.
  - XNU takes 9.7 s to launchd (root, SystemOS and the Data mount).
  - The signature read is now about 6 s, bound by UFS through slot 0's 128 KiB bounce copies (about 0.9 ms per MiB copying).
  - Userland's tail after ~67 s waits on something other than UFS (the driver is under 20% busy). The home screen itself follows the timed Home presses (`offline-hid-auto-home=40`, 40 s after the second frame), so it isn't a boot measure.

## Thermals and power (2026-11-20, `therm1`, `therm2`)

**Every entry now has a thermal limit and a load governor for the CPUs** (`UniXNU-star2qlte/package/Sdm845Thermal.cpp`, a kernel thread that `Sdm845UfsBlock::start` starts right after `cpuFreq`). Before this the clusters sat at their top step for the whole run (`s9cpufreq=99`), at 64–72 °C with the iPad idle.
- **Reading:** every 100 ms the thread reads all of TSENS0 (13 sensors: aoss0, cpu0–3, cluster0/1, cpu4–7, gpu top/bottom) and TSENS1 (memory is sensor 2). It also reads each OSM domain's step (0x920) and 0x704. It reads each CPU's busy share from XNU's own idle accounting (`processor_cpu_load_info` on `processor_array[i]`: 1 − Δidle ticks / Δwall; `recount_processor_usage` keeps idle time current even mid-idle). Every 10 s it logs two kinds of `s9therm:` line. One has the sensors and the hottest CPU sensor over the 10 s. The other has each cluster's step, cap, average MHz over the 10 s, busiest share, the number of step changes and the time capped. **`python3 -I therm-log.py out/logs/<name>.xnu.txt`** turns them into a table (and `--tsv`). These go through the linear UFS log, so they cover the whole run. The GPU probe's older `s9gpu: temp` line is still there.
- **The limit (`s9therm=<°C>`, default 75; `s9therm=0` turns the thread off):**
  - At or above the trip, the hottest CPU sensor (TSENS0 1–10) lowers the big cluster's cap one step every 500 ms, then the little cluster's once big is at 825 MHz.
  - At trip + 10 °C both caps drop to the bottom at once.
  - Below trip − 5 °C a cap comes back up one step a second, little first.
  - Steps are written to 0x920, as `cpuFreq` does.
- **The governor (`s9cpugov=1`, the default; 0 holds each cluster at its cap):** schedutil's rule per cluster, on the busiest CPU's share over the last 100 ms. At 85 % or more a cluster takes its top step. Below that it takes the lowest step at or above 1.25 × the current MHz × the share. It lowers a step only after three ticks in a row ask for less, and the cap always wins. Tables: domain 0 runs 300–1766 MHz in 18 steps, domain 1 825–2803 MHz in 27.
- **0x704 isn't the running frequency here:** it reads 2995 MHz all the time, above both tables. That is LMh's ceiling, and LMh never throttled in either run. The thread's own step is the frequency; it is logged as "vote".
- **`therm1` (`xnu-therm`: `xnu-dev` with `s9cpugov=0 s9therm=60`, 600 s): the limit verified.** With the clusters held at the top step and a 60 °C trip, the cap started stepping big down 4 s after the thread started. It went 2803 → 2092 MHz by 12 s, and from 37 s down to 1689–1766 MHz for most of a minute. After that it settled between 2169 and 2323 MHz (81 cap changes in all). The hottest sensor held around the trip (57–63 °C at idle; single samples up to 66.6 °C, at boot); the 10 s snapshots were 51–59 °C. Before this, the same idle iPad ran at 64–68 °C. The little cluster never needed capping. Full 600 s, no panic, paired 69 s after adb (`dev6`: 70 s), 561,582 syslog lines.
- **`therm2` (`xnu-dev`, the defaults: governor on, 75 °C trip; `experiments/therm-load.sh`: idle, one busy thread for 30 s, idle, two for 30 s): the full 900 s run.**
  - **Boot:** both clusters ran at their top steps from 20 to 70 s (the shared cache and the userland burst), with the hottest sensor at 71–73 °C, then came down.
  - **At idle,** from about 90 s on: the little cluster averaged 300–600 MHz and the big one 825–1050 MHz. Sensors were 44–48 °C, against 64–68 °C at the top step (`dev6`, `exp1`–`exp3`, `therm1`). Memory was 42–45 °C (52–55), the GPU 42–44 °C (48–52).
  - **The load:** each busy step put the big cluster at 2803 MHz within the 10 s report (busy1 at 190–210 s, busy2 at 260–290 s). It peaked at 73.2 °C, so the 75 °C trip was never reached (capped 0 s), and the big cluster dropped back to 825–1000 MHz within 20 s.
  - **Otherwise unchanged:** paired 68 s after adb (`dev6`: 70 s, `exp3`: 64 s), so the boot is no slower. 716,090 syslog lines, 10 crash reports from this boot, no panic, full 900 s.
- **`s9stuck` reports (2026-11-21, `stuck1`, `stuck2`): the rise from ~10 to 202 in `therm2` was 183 false alarms and 9 slow `afcd` reads; no regression.**
  - **The false alarms:** all 183 were the idle threads of the four little cores (none on the big ones), which sit at 300 MHz at idle. 166 had the PC at the interrupt enable in `ml_set_interrupts_enabled_with_debug` (0xfffffff00741d478, first frame in `idle_thread`): a tick that wakes the core is taken once `processor_idle` unmasks interrupts. The rest were in `processor_idle` itself. The sampler's idle filter knew only `machine_idle` and `machine_track_platform_idle`. `therm1` (governor off, the same 100 ms thermal thread) had none, so the slow idle steps cause them, not the sensor thread. **Fix (`Sdm845GpuProbe.cpp`, `stuckTick`):** `processor_idle` and `idle_thread` count as idle, and so does the interrupt enable when its LR or first frame returns into one of them. Each core also remembers its idle thread at its first idle sample and never reports it.
  - **The real ones:** the 8–12 of every run are the boot (launchd and kernel_task in UFS reads, `inflate` of the GPU add-on, the shared-cache mapping) and a few one-offs. `therm2`'s 9 extra were `afcd` (pid 281), every 60–80 s from 330 s to 900 s: `pair-watch.sh`'s `idevicecrashreport` every 60 s, with `afcd` listing and stat-ing ~330 crash reports through APFS on the little cores. At 300 MHz that is 210–370 ms in the kernel. With the clusters at the top step (`exp1`–`exp3`, `dev6`, `therm1`) it stays under 200 ms. `end1` ended at ~244 s, before any. The governor isn't slow to react: it takes the top step at a busy share of 85 % or more on the next 100 ms tick, so a burst runs at most ~200 ms at the bottom step. This is the cost of idling at 300 MHz, not a hang, and nothing was changed for it. If it matters for UI latency, the place to look is a faster load sample than the 100 ms tick (XNU's idle ticks are 10 ms, so a shorter window needs `recount`'s mach-time idle instead).
  - **`stuck1`** (`therm-load.sh`, the new sampler) ended at 99 s and ran no steps. That was a bug in the early end, fixed below ("Ending a run"). Its 14 reports up to then were boot-time, none idle.
  - **`stuck2`** (`SHELL_SCRIPT=experiments/therm-load.sh USB=1 ENTRY=xnu-dev`, hands-off): **9 reports in the full 900 s, none from an idle thread** (`therm2`: 202, 183 idle), with the little cluster averaging 309 MHz from 300 s on (`therm2`: 427). 6 were the boot's (launchd, kernel_task and pid 8, 200–438 ms), plus pids 57, 89 (`OSData::serialize`) and 220 once each. No panic, max 42.7 °C at the end. The Mac's side of the run died at 22:51 (the session's process restarted overnight), so the experiment's load steps never ran, and pair-watch stopped pulling crash reports: there were no `afcd` reports to see. The kernel ran out its 900 s (the end request never came), and the UFS log, pmsg and masking were collected by hand afterwards.
- **The abrupt run ends don't line up with heat.** `m3-linlog2` and `m4-gpu66`–`75` predate any temperature line (it arrived with `m4-gpu114`), so they have no readings. The two later runs that ended abruptly with readings, `fill1` and `full1` (both at ~370 s, `s9wdog=600`), read 62.7–63.4 °C at their last lines (CPU max). Runs that went their full length peaked at 70–72 °C. The sensors' hardware limits (LMh's ceiling here, TSENS's critical reset) are far above that. Since the governor, idle sits at ~45 °C anyway.
- **Not done (power):**
  - **DDR still doesn't scale for the CPUs.** Only the GPU governor votes bandwidth, through the GMU's BW table ("The DDR bandwidth vote", G4). The CPU side would need an RPMh driver: the apps RSC's TCS (`porting.toml` reserves `package/QcomRpmh*`), plus BCM votes for `MC0`/`SH0` and `ACV` from cmd-db's aux data, which the probe already parses. Its use would be lower DDR clocks at idle; the temperatures above don't call for it.
  - **Idle is WFI only** (`drivers/ArmCpu/README.md`: no PSCI CPU_SUSPEND state is entered). Core and cluster power collapse would need ArmCpu to call PSCI CPU_SUSPEND with sdm845's state IDs (Linux's `sdm845.dtsi` idle-states: 0x40000003 little, 0x40000004 big; cluster 0x41000044 through OSI), and the kernel to save and restore a core's state over it. ArmCpu's idle-length rows (`diag=1`) say how much of the time a deeper state would cover.
  - **The battery: done (2026-11-21, `batt1`), see "The battery" below.**
- **The battery (2026-11-21, `batt1`): iOS has a battery level.** `UniXNU-star2qlte/package/Sdm845Battery.cpp`, a kernel thread that `Sdm845UfsBlock::start` starts right after the thermal one, on every entry (`s9batt=0` off, `s9batt=1` logs without publishing, 2 the default).
  - **The hardware** (Lineage's live DT and `/sys`, 2026-11-21): the MAX77705 sits on `i2c@a98000`, QUPv3 wrapper 1's serial engine 14 (i2c-31 in Lineage), pins TLMM 33 (SDA) and 34 (SCL), function `qup14` (slot 2), with external pull-ups. Its addresses: PMIC 0x66, charger 0x69, fuel gauge 0x36, USB-C 0x25, debug 0x62. Its interrupt (PM8998 GPIO 11) isn't needed: the thread polls. UEFI leaves 33/34 as GPIOs driven high (cfg 0x200, OE on), not muxed to the engine, so the bus is **bit-banged** on the two pins at ~100 kHz, as touch does on 31/32 (no GENI or GCC setup at all).
  - **Read only.** Nothing is written to the MAX77705: each read is the address, the register number (to the chip's pointer), a repeated start and the data. The charger's interrupt register 0xB0 clears on a read, so it is never read. A failed read is retried twice with a bus clear (nine clocks, no START).
  - **Registers** (mainline `max77705-private.h`, `max77705_charger.h`; checked against Lineage's `fg_data` dump): fuel gauge 0x06 RepSOC (1/256 %), 0xFF VFSOC, 0x09 VCell (78.125 µV), 0x0A/0x0B Current/AvgCurrent (signed; `fuelgauge,fg_resistor` 2 = 5 mΩ, so 312.5 µA, positive into the battery), 0x08 Temp (1/256 °C), 0x05 RepCap, 0x10 FullCapRep, 0x18 DesignCap (1 mAh), 0x11 TTE, 0x20 TTF, 0x00 Status; charger 0xB2 INT_OK (bit 6 CHGIN_OK), 0xB3 DETAILS_00 (CHGIN_DTLS 6:5, 3 = VBUS good), 0xB4 DETAILS_01 (BAT_DTLS 6:4, CHG_DTLS 3:0: 0–3 charging, 4 done, 8/A/B off), 0xB5, 0xB7 CNFG_00. PMIC ID 5, rev 3; FG DevName 0x6200. Cycles (0x17) aren't published: Samsung keeps the real count in efs (Lineage's `battery_cycle` reads -1).
  - **The log:** one `s9batt:` line every 10 s (seconds since the thread started): percent, VFSOC, mV, mA (and average), °C, RepCap/FullCapRep/DesignCap, TTE/TTF, the charger's raw registers, and "external", "charging", "full". These go through the linear UFS log, so a run records them over time.
  - **iOS:** an `IOPMPowerSource` subclass (`Sdm845Battery`) attached to the platform, as sheng's `ShengBattery.cpp` does. Its keys are the ones 21H461's powerd reads (checked in its strings): CurrentCapacity (RepSOC rounded) of MaxCapacity 100, IsCharging, ExternalConnected, ExternalChargeCapable, BatteryInstalled, AtCriticalLevel (always false), Voltage, Amperage (average), InstantAmperage, Temperature (0.01 °C), TimeRemaining, FullyCharged, AppleRawCurrentCapacity, AppleRawMaxCapacity, NominalChargeCapacity, DesignCapacity, and AdapterDetails (FamilyCode USB host 0xe0004000 when VBUS is there). It registers on the first sane reading and calls `updateStatus` when the percentage or the charger state changes, and every 60 s anyway. A reading is published only if it looks like a Li-ion cell: 2800–4600 mV, no more than 102 %, -20 to 70 °C, and no <5 % above 3.75 V or >95 % below 3.6 V. That guards against a bad read making powerd shut down for a low battery. Samsung's UI percentage is RepSOC scaled by its learned `capacity_max`, so the two can differ by a point.
  - **`batt1`** (`SHELL_SCRIPT=experiments/battery.sh USB=1 ENTRY=xnu-dev`, hands-off, plugged into the Mac, the battery full): no I2C retries in 24 readings. 99.9–100.0 %, 4308–4333 mV, -196 to +92 mA (±0 once settled), 29.5 °C, 3358/3384–3396 mAh, design 3303. Lineage just before: 99.95 %, 4326 mV, 29.3 °C, 3358/3396 mAh. The charger: top-off (CHG_DTLS 3) for the first 50 s, then off (0xB, CHG_OK cleared) at full, with VBUS good throughout. CNFG_00 read 0x15 against Lineage's 0x14: the charger had turned CHG back on by itself. Samsung's driver sets the charger watchdog (WDTEN), and nothing feeds it under UniXNU, so the charger runs on its own defaults, as it did in every earlier run. **iOS took it:**
    - powerd: "Battery poll: full", "Not enforcing assertion timeout on AC power";
    - SpringBoard (UIKitCore): "Updating battery data based on properties" with CurrentCapacity 100, ExternalConnected 1, FullyCharged 1, Voltage 4310; "isOnAC: YES";
    - BatteryCenter: "InternalBattery-0", "Power Source State" AC Power;
    - CoreDuet set `/device/system/batteryPercentage` to 100, and dasd's BatteryTemperatureReader returned 2950.
    
    `stuck2` and `therm2` have none of these lines. No panic, and the boot is unchanged.
  - **Not checked yet:**
    - the status bar by eye (it should show 100 % and the plug);
    - a run on battery (every debug run is on the Mac's USB);
    - a low battery: the sanity limits and powerd's low-battery shutdown are untested.
    
    The test needs a run with the cable out, which the USB debug loop can't do, so the log (pmsg) is the way to read it.
- **Card entry `xnu-therm`:** the limit test above. It is `xnu-dev` with `s9cpugov=0 s9therm=60` and `s9wdog=600`, without `offline-hid-done=720` (past the run's end anyway) and `s9buttons=1`, to make room.

## Wi-Fi (2026-11-21, `wifi1`)

The goal is a root shell over Wi-Fi, so debug and battery runs can go without the cable. **The route and the milestones are in `docs/wifi.md`.** In short:
- Apple's AppleBCMWLANCore can't drive this chip with Samsung's firmware (route a).
- Upstream's sheng runs Linux's ath12k/mac80211/cfg80211 inside XNU, with wpa_supplicant and an Apple80211 front for wifid (`UniXNU/Ath12kWifi`). That is iPadOS 27, arm64e and SM8550 (route c).
- **The plan is route (b):** our own lean driver. PCIe0, brcmfmac's firmware download and msgbuf/FWIL protocol, an Ethernet-style `ifnet` with no wifid, and the WPA2 4-way handshake in the driver. This firmware has no `sup_wpa` (root `README.md`), so the handshake can't be left to the firmware. Then DHCP from the devroot and dropbear on the Wi-Fi address.

- **PCIe0 wasn't up:** UEFI and UniXNU leave it alone. `UniXNU-star2qlte/package/Sdm845Wifi.cpp` is a stage ladder (`s9wifi=1` read only, `2` power and link, `3` BARs and the chip ID). It starts from `Sdm845UfsBlock::start` after the battery thread, and only with `s9wifi`. Its facts:
  - Lineage's live DT (`/proc/device-tree/soc/qcom,pcie@0x1c00000`, needs `adb root`; a copy is in `out/wifi/`): the 88-write QMP v3 PHY sequence, the windows, and PERST# 35 / WAKE# 37;
  - Linux patch `0006`: WL_REG_ON 99, CLKREQ# 36;
  - gcc-sdm845.c, pcie-qcom.c (`init_2_7_0`) and phy-qcom-qmp-pcie.c.
- **Card entry `xnu-wifi`:** `xnu-dev` with `s9wifi=3`, without `offline-hid-done=720` (1008 bytes).
- **`wifi1`** (`SHELL_SCRIPT=experiments/wifi.sh USB=1 ENTRY=xnu-wifi`, hands-off, 6 min, no panic):
  - As left: the PCIe0 GDSC off, its clocks off and WL_REG_ON low (the TBU GDSC and clock were on).
  - After power: WL_REG_ON high, the GDSC on in one poll, and every branch on. The PHY's PHYSTATUS was clear at once (status 0xa6 → 0x84).
  - The LTSSM reached L0 (0x11) 12 ms after the enable, 424 ms after power: **Gen 1 x1**, as Linux had it.
  - The endpoint reads `0x441f14e4`, class 0x028000 (network, other). Its BARs: BAR0 64-bit 32 KiB at 0x60300000 (the register window), BAR2 64-bit 4 MiB at 0x60400000 (TCM).
  - BAR0's backplane window (config 0x80) at ChipCommon gives id **0x10054361: chip 0x4361 rev 5**, as Linux's "BCM4361/5". Lineage's `sys.boot_completed` came back after the run, with `/cache/uboot` clean.
- **Milestone 1, the firmware (`s9wifi=4`, `wifi2`..`wifi4`): done.**
  - **The files:** `scripts/make-wifi-fw.py out/wifi/fw out/wifi/fw-put`. It takes Lineage's `/vendor/etc/wifi/` `bcmdhd_sta.bin_b2`, `nvram.txt_murata_r041_b2` and `bcmdhd_clm.blob` (adb pull, kept in the git-ignored `out/wifi/fw/`). It strips the NVRAM to brcmfmac's form: 229 entries, NUL-separated, padded, token 0xfab3054c, 5,428 bytes. It prints sizes only, since the NVRAM holds a `macaddr`. Then `data-put.sh out/wifi/fw-put s9dev/firmware` puts them on #32 as `/private/var/s9dev/firmware/brcmfmac4361-pcie.{bin,nvram,clm_blob}`.
  - **The kernel** (brcmfmac `chip.c` and `pcie.c`):
    - The cores come from ChipCommon's EROM (0x18111000). There are 12: ChipCommon, two D11s, the CR4 (rev 13, 0x18002000, wrapper 0x18102000), PCIe2 and the PMU among them. EROM's slave type is bits 7:6. `wifi2`/`wifi3` read it from 11:8 and found no wrappers.
    - The CR4 is held with CPUHALT and D11 reset with its PHY clock on.
    - RAM from the CR4's bank registers: 13 banks, 0x150000 bytes at 0x170000.
    - The image goes into TCM through BAR2 (164 ms, read back), and the NVRAM so it ends at the top of RAM.
    - The reset vector (the image's first word) goes to TCM 0, then the CR4 is released.
  - **`wifi4`:** the token in RAM's last word turned into the shared-area address (0x1ffee4) **153 ms** after the CR4 was released.
    - The shared area: flags 0x30040007, so msgbuf protocol version 7; max RX buffer posts 511; ring info at 0x2436f8.
    - The firmware's console (2 KiB ring, logged with MAC-like words masked) shows both cores, `wl0` and `wl1` (RSDB), attaching, `13.50.31 (B2 Network/rsdb)`, ThreadX starting and "TCAM: 512 used: 337".
    - It ends with "dngl_sendpkt: dropped pkt": the firmware sends to the host and there are no rings yet.
    - No MAC-shaped text in any log, no panic, and the phone back in Lineage, clean.
  - Not loaded yet: the CLM blob. It goes over the control ring (`clmload`), so it comes with milestone 2.
- **Milestone 2, msgbuf and a scan (`s9wifi=5`, `wifi5`, `wifi6`): done.**
  - **DMA:** the endpoint is RID 0x100, so its stream is **0x1c11** (Lineage's `iommu-map`). No group had it, so free SMR8 got `0x800f1c10` (mask 0xf, the 16 RIDs from 0x1c10), pointed at a free bank (cb43) with an identity map of DRAM, Normal non-cacheable. The hypervisor kept both writes. The host buffers are `kIOMapWriteCombineCache` (Normal non-cacheable), so no cache maintenance. FSR read 0x400 before and after the scan, the same constant USB's bank shows. No bus vote was needed.
  - **`wifi5`:** the buffers were `kIOMapInhibitCache`, which is Device memory on arm64. `bzero`'s `dc zva` took "Unaligned kernel data abort" on cpu 7. The rest of the kernel ran on, but userland never reached the shell (13-minute run, ended by the watchdog).
  - **msgbuf** (brcmfmac `pcie.c`/`msgbuf.c`, protocol 7): the five common rings are in DMA memory, with v7 sizes (control submit 64×40, RX post 1024×32, control complete 64×24, TX complete 1024×24, RX complete 1024×40). Their bases and sizes are written into the TCM ring descriptors (ringinfo 0x2436f8, ring memory 0x243744). The indices stay in TCM (u16, stride 4), since the flags have no DMA-index bit.
    - Also set up: the scratch and ring-update buffers, the H2D doorbell (PCIe2 0x140), HOSTRDY on doorbell 1 (0x144), and 8 ioctl-response and 8 event buffers of 8 KiB.
    - It is all polled: there are no interrupts yet.
    - The firmware has 40 flow rings, 43 submission and 4 completion rings.
  - **`wifi6`:**
    - `ver` answered first (status 0): "wl0: … version 13.50.31 (B2 Network/rsdb) FWID 01-f1693c6".
    - The CLM blob loaded (11 chunks of 1400 bytes, `clmload_status` 0, "API: 18.2").
    - `scan_ver` is unsupported (-23), so escan v1 is used.
    - `WLC_UP` 0; `event_msgs` is 64 bytes, with ESCAN_RESULT (69) set.
    - The escan finished in **2233 ms: 6 distinct networks, 3 on 2.4 GHz and 3 on 5 GHz, 2 hidden** (18 results in 18 events). Lineage/Linux saw 6–7 here.
    - Only counts are logged: BSSIDs are kept in memory to count distinct ones, and no SSID or BSSID is printed. MAC-like words in firmware strings are masked.
    - The firmware's console: "Hostready Enabled?N" (no host-capability word written; harmless so far), and both cores enabled.
    - No panic. The shell and experiment ran, and the phone came back to Lineage, clean.
- **Milestone 3, association and DHCP (`s9wifi=6`, `join1`, `join2`): done.**
  - **The config:** the owner runs `scripts/make-wifi-conf.py out/wifi/secret/wifi.conf` in their own terminal (it asks for the name and the passphrase, derives the PMK with PBKDF2 and writes `ssid=<hex>`, `pmk=<hex>`, mode 600), puts it on #32 with `data-put.sh out/wifi/secret/wifi.conf s9dev/etc/wifi.conf 0600` and removes the local copy (`rm -P`). The kernel reads `/private/var/s9dev/etc/wifi.conf` and zeroes its buffer. Never read saved networks from Lineage or the Mac; never commit the file. `out/data-copy/` images hold it too.
  - **The join, in the driver** (`join()`): an RX pool of 256×2 KiB on the RX post ring, a TX pool of 64×2 KiB, flow ring 0 (ring id 2, 512×48) created on the link, `wsec` 4, `wpa_auth` 0x80, our RSN IE (CCMP/CCMP/PSK) through `wpaie`, then `WLC_SET_SSID`. `sup_wpa` is unsupported (-23), so the 4-way handshake is ours: PTK by PRF-SHA1, MICs by HMAC-SHA1 with the KCK, the GTK by AES key unwrap with the KEK (`libkern/crypto`), keys set with `wsec_key` (164-byte `wl_wsec_key`). Group rekeys are answered too.
  - **The interface:** `s9wl0`, an Ethernet `ifnet` (`ifnet_allocate_extended`, legacy model), with DHCP done in the driver over raw frames. The lease's address goes to `/private/var/s9dev/run/wifi.addr` (mode 600, emptied at join start), since iOS has no `ifconfig` in the shell's PATH. It is never logged; the kernel logs states and counts only.
  - **`join1`:** the join worked, but the experiment used `ifconfig` and `awk`, which this shell doesn't have.
  - **`join2`:** link up 2.3 s after `set_ssid`, the handshake done (message 3's MIC ok, group key found, both keys installed with status 0), **a DHCP lease in 201 ms**, `s9wl0` up. **ssh from the Mac over Wi-Fi: exit 0, uid 0.** No panic; the phone back in Lineage. The first message 1 was missed because the flow ring didn't exist yet; the AP's retry worked. (Creating the flow ring before servicing RX would fix it.)
- **Milestone 4, `dev-ssh.sh` over Wi-Fi (`join3`): done, with the cable still in.**
  - `s9devd` has a second child (`wifi_watch` in `package/s9devd-ios.c`) that reads `wifi.addr` every 5 s and keeps a second dropbear on that address, port 22, keys only, restarting it when the address changes or it exits. Its output goes to `/dev/null`, since dropbear logs client addresses.
  - `dev-ssh.sh --save-wifi` (over USB) keeps the address in `out/devroot/wifi.addr` (git-ignored, mode 600, not printed). Then `WIFI=1 ./dev-ssh.sh ...` logs in over Wi-Fi with no iproxy and no cable.
  - `experiments/wifi-join.sh` checks both.
  - **`join3`** (new devroot on #32): the lease in 103 ms, the Wi-Fi dropbear started by `s9devd` (not by hand), ssh over Wi-Fi exit 0 in 1 s, and **`WIFI=1 dev-ssh.sh` answered uid 0**. No panic; the phone back in Lineage, clean. The first EAPOL message 1 was missed again (flow ring not yet created).
  - **iOS's own syslog** carries addresses once `s9wl0` is up: rapportd logs MACs (it now finds the Mac over Bonjour) and the kernel's `ip_input_check_interface` logs packet IPs. `pair-watch.sh`'s `mask` now masks MACs, IPv6 and dotted quads too; `join1`..`join3`'s syslogs were masked in place.
  - **Not tried yet:** a run with the cable out. `timed-run.sh` still needs adb and USB to stage the card, watch the boot and end the run; the shell itself no longer does.
  - Interrupts (MSI through the GIC's SETSPI, `qcom,msi-gicm-addr` 0x17a00040, SPI base 0x2c0) can still wait; polling works.

## Next

- **Debug loop** (2026-11-20, see "The debug loop over USB"): use `USB=1 ENTRY=xnu-dev ./timed-run.sh <name>` and `./dev-ssh.sh` for new work. Pairing works hands-off since `pair2` (the UDID fix, `pair-sync.py`), so every `USB=1` run on `xnu-dev` gets `<name>.syslog.txt`, `idevicecrashreport` copies and AFC with no tap. Several questions per boot: write an experiment (`experiments/template.sh`) and run `SHELL_SCRIPT=experiments/<x>.sh USB=1 ENTRY=xnu-dev ./timed-run.sh <name>`. The steps' output, exit status and timing go to `<name>.script.txt`, pulls go to `<name>.pull/`, and steps are read-only unless `RW=1` ("Experiments" under "The debug loop over USB", `exp1`/`exp2`). Open: a way to read the unified log on the phone without pairing (a small `log`-like tool on `OSLogEventLiveStream`, signed into the trust cache); a `sysctl` in the devroot (iOS has none) and a way into the IORegistry (ioreg is launch-constrained; a small IOKit tool signed into the devroot would do). Runs with a `SHELL_SCRIPT` end once it is done (`end1`, "Ending a run"; `KEEP=1` to keep the window).

0. **Scaling** (2026-11-20, see "Scaling"; touch and the CPU clocks are done). `xnu-full` is the geometry: 720 x 1380 points at the panel's own pixels, with 100 black rows over the rounded corners at the top and bottom. Next: a wallpaper for `720w-1380h@2x~ipad` (WKWallpaperBundle finds none), and check the home-screen widget grid at this size. Use `xnu-full`'s display args for new entries.
1. **Speed** (2026-11-20, see "Boot speed"): the iPad is on the Mac's USB 65 s after it leaves adb (was 95–98 s), with the signature read in parallel and queued UFS reads. A run with a `SHELL_SCRIPT` now ends once the script is done (done 2026-11-20, `end1`: 6 minutes instead of 16; "Ending a run"). Next, in order of payoff:
   - the firmware's waits: rEFInd's ~3 s and UniXNU's menu timeout (2 s in a run, 8 s by hand; `unixnu.toml`);
   - the signature read (~6 s, UFS-bound): queue its 1 MiB reads across the slots too, or larger commands than 128 KiB;
   - a persistent 4K-hash cache, which would drop the 3 GB read altogether. It needs a trusted place to keep the hashes, so it weakens the chain unless they are signed.
2. **Thermals and power** (2026-11-20, see "Thermals and power"): the limit and the governor work. Next:
   - a live reading from the shell: a sysctl the board registers, and a small `sysctl` tool in the devroot;
   - the battery (done 2026-11-21, `batt1`, "The battery"): check the status bar by eye, and a run on battery and a low one (the log over pmsg, since the USB loop needs the cable);
   - CPU-side DDR votes (an RPMh TCS driver) and PSCI CPU_SUSPEND idle states, if power matters more than it does now.
3. **Real verification,** if wanted: build a VerifiedRoot policy for the two images and hash reads in `Sdm845UfsBlock`.

**Card entries** (`card/EFI/UniXNU/unixnu.toml`, cleaned up again 2026-11-21; the menu's default is `xnu-use`, with an 8 s timeout, for booting by hand: `README.md`, "Booting by hand"): `xnu-use` (everyday: `xnu-dev` with `s9wdog=86400`, six Home presses at boot instead of 40 and `s9frame=150`), `xnu-full` (the display and Metal geometry to copy for new entries), `xnu-dev` (the debug loop, now with Wi-Fi, `s9wifi=6`: ~6 minutes for `snapshot.sh`, 16 with `KEEP=1` or no `SHELL_SCRIPT`), `xnu-boot` (see "Boot speed"), and the menu's `hello`, `reset` and `shutdown`. `timed-run.sh` boots `ENTRY=` (default `xnu-dev`) with a 2 s menu (`TIMEOUT=`), set in the card's copy only, and runs `card.sh menu` at the end to put the by-hand menu back. `xnu-wifi` became `xnu-dev`. `xnu-therm`, `xnu-boot-serial` and `xnu-boot-hash` were removed: their args are in git history, in the toml before the commit that added `xnu-use`, like the 30 older experiment entries named in this page and in `README.md` (before "UniXNU: clean up the card entries").

## Rules for working on the phone

- **Pin the serial:** always use `adb -s` with the S9+'s serial (`unixnu-s9plus/serial.local`). Another phone is often on adb too.
- **Wi-Fi redaction:** filter `wifi|wpa_supplicant|SSID|BSSID` out of logcat before printing it. Never print network names, MACs, IPs or passwords.
- **Chip ID:** never print, store or commit the phone's `unique_chip_id`.
- **The microSD card holds Windows and the boot ESP.** Don't reformat it.
- **Leave the phone as you found it:** in Lineage, `/cache/uboot` holding only `android.env` and `os`, and rEFInd's default on S9Diag.
- **Debug runs:** prefer `xnu-dev` with `USB=1` and inspect the live system with `dev-ssh.sh` (read-only by default; anything it changes on #32 persists). Don't edit `timed-run.sh` or the scripts it starts (`pair-watch.sh`, `usb-watch.sh`, `dev-ssh.sh`, `dev-pull.sh`) during a run. A payload for `xnu-dev` must carry `out/devroot/owner-trust.bundle`, matching what `data-put.sh` put under `s9dev/`.
- **Ask first:** don't repartition or write to `userdata` unless the owner asks.
- **Re-partitioning flashes:** an Odin flash with a PIT puts the stock layout back and wipes #30 and #31. The carve commands are in `README.md`, under "The `unixnu` partitions".

## Backups (in `out/`, ignored by git)

`out/carve-backup/` holds:
- `sda29.img.gz`: the raw `userdata` from before the shrink, 8.8 GB.
- The sgdisk backups and `--print` listings of the partition table, from before and after.
