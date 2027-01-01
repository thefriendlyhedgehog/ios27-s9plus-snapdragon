# Handoff: iOS 27 on the S9+, "usable like a normal jailbroken phone" (2026-12-07, updated 2026-12-12)

The owner's goal: iOS 27.2.1 (24B156) on the S9+ usable like a normal jailbroken phone. The repo rules are in `../AGENTS.md`. The full history is in
`docs/ios26-27.md`, section **G5** (and M7/M8 for Wi-Fi and JIT). This file is the short version for the next session.

## Phone and Mac state now

- **The phone** is idle in Lineage, `/cache/uboot` holds only `android.env` and `os`, rEFInd is on S9Diag, and adb is unrooted (checked 2026-12-17 after icon11).
- **#30 holds gpu bundle 0073 since 2026-12-26** (see "Late Swift timers"); what follows is the older 0044 state. It was (`out/gpu-24B156-0044/root`: 0043 plus per-draw timing, `turnip-draw-times.patch`, inert without
  diag=1; before it 0043, `turnip-pass-samples.patch`; copied 2026-12-17 with the owner's yes by `G=out/gpu-24B156-0044/root experiments/gpu0041/put.sh`, all 6 files read back
  equal) and devtools `c2ac1700…` (`s9hid tap/swipe`, `s9frames`, 2026-12-12). Every payload must be built with
  `--trust-cache ../unixnu-s9plus/out/gpu-24B156-0044/owner-trust.bundle` (`e947bfa2…`: the ALS bundle plus the 0044 plugin, pinned in
  the 24B156 profile) and booted with `CODE_RANGES=$PWD/out/gpu-24B156-0044/S9CodeRanges-24B156-gpu-0044.bin` (the scroll and user
  run.sh default to it). Rolling back: `G=out/gpu-24B156-0043/root experiments/gpu0041/put.sh` in a boot (bundle 0043, trust `45116e2c…`).
  #30 also has Reduce Transparency on (the owner's choice, 2026-12-17).
- **The 24B156 OS and SystemOS images are mounted** right now. They unmount when the Mac restarts. Before any `s9-code-ranges.py` or
  `build-devtools-ios.py` run, check `mount | grep iOS27-IPSW`. If they're missing, remount them with the Bash sandbox off (`hdiutil` is refused):
  `cd ../iOS27-IPSW/24B156 && diskutil image attach --readOnly --mountOptions nobrowse --mountPoint "$PWD/os/mnt" os/os.dmg`
  (the same for `systemos`). A manifest built without them has ~4 files instead of 3,814 and breaks the boot.
- **The scratchpad gets wiped between sessions.** Keep test scripts somewhere durable, or rewrite them. For example, the g5w app loop is 20 bundle IDs in
  a zsh array, then `s9hid volup` + `s9open <id>` each, for 5 rounds. It needs a zsh array, not a plain string.
- **the Linux PC isn't used any more.** On 2026-12-07 the owner removed the mainline and Lineage trees on purpose. All iOS 27 work builds and tests on
  the Mac.

## Done and verified on the phone

- **PAC traps fixed (g5w):** the code-signing validation bitmap let re-read code pages skip the PAC rewrite, which caused 7.5 M traps in g5s.
  `s9-pac-no-cs-bitmap.patch` turns that shortcut off. `s9-pac-trap-repair.patch` repairs any page that traps anyway and logs it
  (`kern.s9_pac.repairs`, "s9 pac repair #" lines). Result: 0 traps over 98 app opens. If `kern.s9_pac.traps` climbs again, read the repair lines first.
- **GPU faults under load: likely fixed (g5s, g5w).** `turnip-darwin-bo-check.patch` fixes the `darwin_bo_finish` race, which wiped a live BO
  reused from the cache. g5s had 158 opens and 11,781 submissions with no fault, and g5w had 98 opens with no SMMU fault. The patch also reports
  any GPU address below 4 GiB ("tu bo pid" lines in s9klog). If one shows up, read it.
- **A GPU hang no longer kills the GPU (g5n):** `replayVm` in UniXNU `drivers/Adreno740/NativeAdrenoSubmit.cpp`. The entry
  `xnu-ios27-daily-gpu-hang` repeats that test.
- **A GPU device loss no longer freezes the screen for good:** the Metal bridge ends the process on `DeviceRecovered`, and launchd restarts
  backboardd. This depends on the restarted backboardd getting a device (see open problem 1).
- **56 apps** (Safari, Notes, Mail, Maps, App Store, Camera…), from the staged system apps plus a migration bump (see G5).
  Apps get the GPU through `s9gpugrant=*`.
- **Correct clock** (`s9-rtc-calendar.patch`, offset 1790712371, re-read it if the battery ever dies), Settings without the boot stall,
  `deny-exec=@ exec-waive=@` presets, and `s9open` for opening apps and URLs hands-off.

## Installable by others (started 2026-12-12)

- **`INSTALL.md`** is the guide for a new phone: requirements, the boot chain, the carve, the Mac build, `install/make-p30.sh`
  (a whole #30 image built on the Mac; not yet written to a phone), and booting.
- **`xnu-ios27-user`**: `daily-gpu` with `s9wdog=2000000000`, so nothing resets the phone while the kernel runs. `m4-ios27-user1`
  held over 95 minutes (18 app opens, SpringBoard 33 and backboardd 68 throughout). Long runs need `WAIT=` past their length
  (once.sh gave up at 5400 s), or end them with `dev-ssh.sh --end`. Watcher: `experiments/user/run.sh`.
- **`make-unixnu-root-image.py`** now decrypts the AEA OS images (UniXNU's `decrypt_aea`); its `unixnu-systemos.img` matches #31
  byte for byte (`5dd68405…`) and `unixnu-os.img` this phone's original #30 (`fc1e99eb…`). Output in `out/root-image-check/`.
- **`install/make-p30.sh`** built `out/p30-check/p30.img` (sha256 `39376228…`, without sudo, so Data's files are uid 501 as on
  this phone's first Data volume); its volumes, tools and migration setting were checked read only.
- **Fresh install tested (2026-12-12/13, approved: back up #30, write the fresh image, restore):**
  - `install/p30-put.sh backup` kept #30 as `out/p30-backup/p30-before-fresh.img` (sha256 `556ae94d…`, read only).
  - **fresh1** (p30.img `39376228…`): booted, 57 apps installed by 464 s, SpringBoard 33 / backboardd 68 never restarted, but
    the screen was Setup's language picker and every app open was refused. mobile's home on 24B156 is the User volume (root74),
    and a fresh one has no `com.apple.purplebuddy`; this phone's got `SetupDone` by hand in root75.
  - `make-p30.sh` now writes UniXNU's skip-setup preferences (purplebuddy, purplebuddy.notbackedup,
    managedconfiguration.notbackedup, springboard's purplebuddy watchdog exception) into User's `Library/Preferences`.
  - **fresh2** (p30.img `5ba10014…`): no Setup; apps installed by 457 s; Maps, Calendar and Clock opened (the first three opens,
    before ~650 s, were refused). iOS asks "Trust This Computer?" since a fresh install isn't paired; nothing taps it.
  - **fresh3** (second boot of the same install): all six opens worked, Settings included, and **Settings draws its glyph icons
    and says "iPhone"**: the product fix below works once the MobileGestalt cache is fresh.
  - #30 restored from the backup afterwards (see below for the check).
- **Still to do:** publishing the repos (both are private, and the UniXNU submodule commits are local). A clean clone builds and boots (2026-12-21).

### Settings' blank glyph icons (2026-12-12, product1)

- **Seen in user1:** Settings' sidebar rows (Battery, General, Accessibility…) have no icons; app-image icons (Game Center, iCloud)
  draw. CoreUI logs `couldn't get 'kMGArtworkDeviceIdiom' / 'kMGArtworkDisplayGamut' / 'kMGArtworkGraphicsFeatureSetClass' from
  MGCopyAnswer` (84 times in user1), and Preferences "invalid product id".
- **Cause found:** the 24B156 profile never had an `[adt.product]` section (the iPadOS 17 profile set idiom and gamut), and the
  board kept only the iPad subtype 2224. `board.toml` now has the iPhone 11 values from 24B156's own n104ap device tree (phone
  idiom, subtype 1792, scale 2, APPLE6 feature set), with sRGB gamut for the 8-bit frames. The payload on disk has it (the old one
  is `out/payload-before-product.img`).
- **Not yet seen to work:** product1 (20 s of shell; the watcher's uptime regex read `usec`, fixed since) still logged the same
  faults. MobileGestalt answers from its cache, keyed by build and platform UUID, so the change can't show until
  `/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache/Library/Caches/com.apple.MobileGestalt.plist`
  is deleted on #30 (a #30 write: ask first) or #30 is rebuilt (`install/make-p30.sh`). Expect the layout to change too: with no
  idiom, Settings shows the iPad split view.
- **Seen to work on a fresh #30 (fresh3, 2026-12-13):** Settings says "iPhone" and draws its glyph icons (Software Update,
  AirDrop, Screen Capture, AutoFill, Date & Time, Language & Region). It still shows the sidebar button (iPad-style split view).
  This phone's restored #30 still has the old cache, so its Settings stays blank until that file is deleted (ask first).
- **mgcache1 (2026-12-13, approved: delete the MG cache on #30):** `root-put.sh` wrote 66 blocks; #30 is now
  `out/p30-backup/p30-mgcache.img` (`b0f78665…`). Settings says "iPhone" ("preferences for iPhone", "iPhone Storage") but the
  glyph icons still don't draw, so another cache built under the old identity holds blank icons. The likely one is
  LaunchServices' icon store, `/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.lsd.iconscache/Library`
  (mode 000 like the MG cache's). Clearing it is a #30 write: ask. The same boot also showed "Trust This Computer?" on this #30
  for the first time (the dev shell still came up), probably lockdownd seeing a different device class.

### Brightness: research only (2026-12-12)

- **The iOS side exists upstream:** `unixnu-ref/sheng/package/AppleARMBacklight.cpp` (ShengBacklight) answers CoreBrightness
  (backlight-control, IODisplayParameters brightness, nits range on iOS 27, fades on its own work loop). Only its hardware write
  (I2C to two KTZ8866 chips) is sheng's; the S9+ needs a DSI command write in its place.
- **The DSI side, from mainline `drivers/gpu/drm/msm/registers/display/dsi.xml` and `dsi_host.c`:** dsi0 at 0xae94000 (0x400).
  SDM845's controller is 6G v2.2.1, so every register sits 4 bytes past the XML offset: CMD_DMA_CTRL 0x3c (FROM_FRAME_BUFFER
  bit 28, LOW_POWER bit 26), DMA_BASE 0x48, DMA_LEN 0x4c, TRIG_CTRL 0x84 (DMA_TRIGGER bits 0-2, SW = 4), TRIG_DMA 0x90,
  INTR_CTRL 0x110 (CMD_DMA_DONE bit 0, its mask bit 1). A command goes into a DMA buffer the display SMMU maps, as
  `header[1], header[2], header[0], 0x80 | 0x40 (long)`, then the payload, padded with 0xff to 4 bytes; then DMA_BASE, DMA_LEN,
  TRIG_DMA = 1, and wait for CMD_DMA_DONE. Read the version (base + 4 + 0x1f0) and these registers in a boot before writing any.
- **The panel side is the open question:** mainline's `panel-samsung-s6e3ha8.c` has no backlight control at all, and Samsung
  AMOLED panels of this age often set brightness through gamma/AID/ELVSS tables (0xca, 0xb1, 0xb5 under the F0/FC test keys)
  rather than DCS 0x51. Samsung's downstream `ss_dsi_panel_S6E3HA8_AMB622NP01` driver (Lineage's kernel source) has the real
  sequence. Read that first.
- **Samsung's panel driver (read 2026-12-13, `droidian-starqlte/android_kernel_samsung_sdm845`, GPL-2.0,
  `drivers/gpu/drm/msm/samsung/S6E3HA8_AMB622NP01/`):** no 0x51. Normal brightness is a packet of up to 50 commands
  (`TX_BRIGHT_CTRL`): AID 0xB1 (a per-level table, `B1 0B 74` at level 0), ELVSS 0xB5, VINT 0xF4, IRC 0xB8, and gamma 0xCA (35
  bytes, generated per candela by `ss_dsi_smart_dimming_S6E3HA8_AMB622NP01.c` from the panel's OTP), latched by `F7 03` under the
  `F0 5A 5A` / `F0 A5 A5` key. Platform levels 0-50000 map to candela through `samsung,candela_map_table_revA`. The panel is in
  DSI command mode with a TE pin, so a command has to go between frames (MDP's transfers), not over them.
- **A first step that may be enough:** AID alone (B1, emission duty) with the gamma left as UEFI set it, under the F0 key and
  latched with F7 03. Mainline's init writes `B1 00 0C` (AID 0%). Read the AID table and the smart-dimming file before writing
  anything to the panel.
- **The DSI command path works (2026-12-13, card entry `xnu-ios27-dsi`, `LegacyDisplayProbe.cpp` s9DsiProbe/s9DsiRead):**
  - dsi1 (`s9dsi=1`, reads only): DSI0 is 6G v2.2.1 (`0x20020001`); CTRL `0x1f5` (enabled, command mode, 4 lanes, clocks);
    CMD_DMA_CTRL `0x14000000` (from memory, low power); TRIG_CTRL `0x4` (software DMA trigger); UEFI's last command was 0x84
    bytes at `0x9a680000`; INTR_CTRL `0x500` (no interrupt enabled: polling works); ACK_ERR 0.
  - dsi2/dsi3 sent nothing: DMA_BASE is 32 bits, and XNU put both an IOBufferMemoryDescriptor with a 4 GiB physical mask
    (`0x10b0fe000`) and the kernel image (`0x103dd3000`) above 4 GiB.
  - dsi4: the command page is the splash region's last page, `0x9f7ff000` (reserved, past the 1440 x 2960 frame; the display
    SMMU bank keeps 0x80000000-0xffffffff identical under dpu-scanout=2). Every transfer finished in 2 polls (20 µs) with no
    errors, and iOS ran on (SpringBoard 33). The panel answered DCS 0x0a with `0x9f` (booster, awake, normal, display on) and
    0xda/0xdb/0xdc with `d1 14 43`. RDBK_DATA0 holds `0x21 <data> <ecc>`: response type 0x21 in the top byte, as mainline's
    ntohl expects.
- **The panel takes standard DCS brightness (dsi5, dsi6):** before any write, 0x52/0x54/0x56/0x5f read 0 (0x0c reads 0x77, so
  absent registers aren't the reason). After 0x53 = 0x20 and 0x51 = 0x03ff, 0x52 reads `0x03ff` and 0x54 `0x20`. Whether 0x51 changes
  the light is not yet seen.
- **The driver (light1, 2026-12-13, entry `xnu-ios27-backlight`, `s9backlight=1 s9backlight-floor=64`):**
  `package/Sdm845Backlight.cpp` (+ `Sdm845BacklightProbe.cpp`, built by `scripts/build-sdm845-ufs-probe.py`) is sheng's
  AppleARMBacklight service with DSI 0x51 writes in place of the KTZ8866 I2C. It sets the panel to 1023 with brightness control on,
  publishes as AppleARMBacklight with `backlight-control`, and the UI runs on (SpringBoard 33, frames advancing; sheng's int-236
  display-server stall didn't happen). **But CoreBrightness never set a brightness:** no setProperties call, and SpringBoard logs
  "Not reading brightness for display (null): control availability is 0 (… BrightnessSystemClient Code=1 "Failed to retrieve the
  response of correct type.")". backboardd's CoreBrightness set-up happens before the syslog capture starts (dev shell up), so
  the next step is to see it: restart backboardd from the dev shell with log streaming on, or read CoreBrightness's
  `CBDisplayContaineriOS`/`findBacklight` path for what an iPhone identity needs beyond iPadOS (sheng's notes are for iPadOS 27).
  The 0x52 readback got a 1-byte reply in light1; the service now sets the maximum return size to 2 first (light2: reads 1023).
- **light3 (backboardd restarted from the dev shell 20 s after it came up, with `PRE=` in `experiments/user/long.sh`):** the
  respring worked (backboardd 388, SpringBoard 392), and the fresh CoreBrightness logged: "Adding module for display with ID = 1
  uuid:(null) builtIn:1", "VMBLControl started", "Set VM Mode 3 BLControl", "Device does not have Grimaldi capability", "Cannot create
  module without Grimaldi endpoint", "CBBrightnessBroadcaster init failed". BrightnessControl logs "<private> is not supported" and
  QuartzCore "Display 1, no brightness handler registered"; still no setProperties call. So iOS 27 on the iPhone identity wants more
  than sheng's iPadOS service gave: the unredacted "not supported" value (private logging on: a `com.apple.CoreBrightness` /
  `BrightnessControl` logging profile in the dev shell) and what "Grimaldi" (CoreBrightness's display/ALS endpoint) is matched on are
  the next things to read. The dev shell has no `awk`.
- **From the 24B156 shared cache (SystemOS #31's `dyld_shared_cache_arm64e`, `ipsw dyld str` / `extract`, read on the Mac):**
  - "Grimaldi" is an ambient-light module (`CBGrimaldiModule`, `GrimaldiAPDSEventSource`, rear lux): not on the brightness path.
  - BrightnessControl's `BCAppleBacklightBrtControl` finds the panel by `IOPropertyMatch` `backlight-control`, in three
    flavours: DCP (`dcp-brightness-node`), DFR and BuiltIn. It reads `IODisplayParameters` `brightness`, `BrightnessMilliNits` **and
    `BrightnessMicroAmps`**, and calibration keys incl. `milliAmps2NitsScaleFactor`, `MinNits/MaxNits(Panel)`, `edr-max-nits`,
    `user-accessible-max-nits`. iPhone 11's LCD backlight is current-driven, so the iPhone path likely wants the microamp keys,
    which sheng's iPad service doesn't publish. "%@ is not supported" exists in both BrightnessControl and CoreBrightness.
  - `-[BCAppleBacklightBrtControl initWithService:]` (`ipsw dyld disass <cache> --cache <scratch>/dsc.a2s --symbol …`; the
    cache's own folder is read-only): reads `IODisplayParameters` (brightness min/max, BrightnessMilliNits, BrightnessMicroAmps),
    `CapabilitiesVersion`, then searches the service for `dfr-brightness-control` (DFR), `dcp-brightness-node` (DCP), energy-saving,
    thermal-mitigation(-min-cap), force-brightness-control, backlight-marketing-table(-force), backlight-calibration-parameters
    (lMidPanel, milliAmps2NitsScaleFactor), the EDR timings and EDRPotentialHeadroom. Nothing there obviously refuses our service, so
    the open question is whether CoreBrightness creates a BCAppleBacklightBrtControl at all on this identity (its matching and
    `copyAvailableControls`), or stays in "VM Mode 3" without one. Its methods: initWithService:, setNits:error:,
    copyProperty:error:, setProperty:value:error:, newMonitorWithHandler:error:, copyAvailableControls, getNitsWithError:.
  - Found: `-[BrightnessSystemInternal init]` picks the control's mode from `_CBU_IsVirtualMachine()` (MobileGestalt
    `IsVirtualDevice`, which follows the ADT's `vmm-present = 1`, set in board.toml for AMFI): 3 → VMBLControl, which drops every
    request. UniXNU already knows this (`scripts/appsync/BacklightMode.m`, sheng records: mode 3 → 1 in backboardd through AppSync).
    Here, without AppSync: a page-in text fixup turns that `bl` (0x22d2b3ce8, cache `.38` offset 0x4eb3ce8, `82f60094`) into
    `mov w0,#0` (`00008052`); `xnu-ios27-backlight` carries it as `text-fixup0` (line 1003 characters).
  - light4 (2026-12-13): the fixup applied; CoreBrightness set 500 nits → `s9backlight: request 1: level 1023`, then at the first
    display-off 0 nits → level 64 (the floor). Each later wake set the factor back to 1 but no brightness followed: the fade back up
    runs on CBFrameLink, a CADisplayLink in backboardd ("Framelink @60.0Hz", then no "Display fade callback"), and
    NativeLegacyDisplay sends vsync messages only with `vsync=<Hz>`, which no entry set. The UI is unaffected (the render server
    keeps its own 1/60 s). 5 apps opened, SpringBoard and backboardd stable, 1500 s watchdog end.
  - light5: the same plus `vsync=60` (line 1012 characters). 4 requests: 1023, 64 at display-off, then 493 (240.8 nits) only at
    10:42:58, five minutes after the wake's factor 1 (10:37:38) and just when the next auto-dim began; the three later wakes restored
    nothing. So the fade still stalls until some other event; whether the vsync tick ran is not visible (nothing prints its counters).
  - light6: `s9backlight=2` adds "s9backlight: watch" each minute with `native_legacy_vsync_count`, and the request line carries it.
    It read 0 throughout, but the count only counted with the diagnostic ring; light7 counts always and read 1 (the tick's start):
    the tick is never armed, because no iOS client registers for this framebuffer's vsync messages. So CoreBrightness's
    CADisplayLink can't fire here and `vsync=` doesn't help.
  - `__DisplayEvaluateClocking` (0x22d257320) uses the Framelink only while the display's byte 0x159 is 1; otherwise it clocks the
    fade with `__DisplayScheduleTimer` at the same rate. light8: `text-fixup1` turns its `b.ne` at 0x22d2575ec (cache `.38`
    offset 0x4e575ec, `e1030054`) into `b` (`1f000014`), so every fade runs on that timer. For room, `vsync=60`, `exec-log=1` and
    `IOUSBDeviceController-debug` are out of the entry (1019 characters).
  - light8 (2026-12-13): both fixups applied; 549 requests, 248 "Setting BL nits", 0 transfer errors. Each display-off fades down
    (235 → 2 → 0 nits, level 64 under the floor) and each of the five wakes fades back to 240.8 nits (level 493, CoreBrightness's
    default slider point); the first fade took 500 → 240.8 nits. SpringBoard and backboardd stable, 57 apps, five opens.
  - Made the default: the two fixups are board.toml `text_fixups` (the device tree, no command-line room needed) and the service
    starts unless `s9backlight=0` (2 adds the watch line). The two go together: mode 1 without the service would leave QuartzCore
    waiting on a backlight (sheng int-236).
  - light9 (2026-12-13), the everyday `xnu-ios27-user` with no backlight arguments: both fixups applied from the device tree, the
    service started by itself, 417 "Setting BL nits" and 0 transfer errors; each wake faded back to 240.8 nits (the last at 13:25).
    Nine opens over 45 minutes, SpringBoard 33 and backboardd 68 throughout, 57 apps.
  - Not yet seen: whether 0x51 changes the light you see (the panel takes and reads back every level; a look at the phone while
    moving the Control Center slider settles it). There is no ambient light sensor driver, so auto-brightness has 0 lux.
- **Testing it needs eyes or a camera:** fb-shot reads memory, not light, so a hands-off check needs another phone's camera pointed at
  the panel or the owner watching.

### A clean clone boots (2026-12-21, m4-ios27-clone2)

- Fresh clones of the five changed repositories plus the uncommitted changes, INSTALL.md section 4 step 5, then
  `scroll/run.sh` from the clone with the clone's own scripts: kernel `402624a8…`, 9 files put on the card, Settings 18.8 30.5
  33.2 28.2 27.7 28.2 frames/s, home 29.9, no panic, widgets and Settings drawn right. Build logs in `out/logs/clone2-build/`.
- Reused, not rebuilt: gps2's trust bundle, 0066's code ranges, the UEFI image, the SSH key, and everything on #30 and #31.
- `build package` failed once: BaseTools' VfrCompile makefile races under `-j` (1 of 6 clean builds in a loop). UniXNU's
  `package/build.sh` now repeats with one job and also checks that VfrCompile exists.
- The scripts take the phone's serial from `serial.local` through `serial.sh` (new); this run used it.

## Open problems, in the recommended order

1. ~~**Black screen when a restarted backboardd gets no Vulkan device.**~~ **Fixed 2026-12-11 (g5x–g5z), see G5 "The black screen
   after a GPU fault".** A process table that failed in a fault's window quarantined the context's shared buffers; now it doesn't,
   its jobs are dropped at recovery, its connection gives its row back, and a fault re-latched before the reset is ended after it.
   g5z: two forced faults in a row, each taking backboardd's table; backboardd 68 → 418 → 492, every mount succeeded, the UI came back
   both times. Entry `xnu-ios27-daily-gpu-fault2`, watcher `experiments/g5x/watch.sh` (`WAKE=1`). The kernel and payload on disk have
   these fixes (kernel `804de313…`); nothing on #30 changed.
   **2026-12-12 (early1):** recovery now starts as soon as a latched fault is seen, and table audits under a latched fault are put
   off. Both forced faults: tables lost 0, backboardd never restarted. Turnip now reports a lost device on a refused stream (not yet
   exercised on the phone).
2. **Scroll lag: measured; now GPU-bound (2026-12-12), see G5 "The fb-bgra lockups were the screenshot".** With `fb-bgra=1` (in the
   everyday GPU entry `xnu-ios27-daily-gpu`) every frame goes straight to the panel. The fb-bgra lockups (5 in 9 boots) were the
   diagnostic screenshot's `readBytes` of write-combined Metal pages; fixed in GopFramebuffer, bgra10 held 40 opens and 42 shots.
   A real scroll (`experiments/scroll/run.sh`, injected swipes): Settings 10.5 frames/s with fb-bgra vs 9.1 without, and the panel
   rate equals the render server's, so the next gain is in the GPU or render server, not the display. ~~Not yet known why the latched
   intervals sit at multiples of 33.3 ms.~~ **2026-12-16 (sleep11, scroll3/4):** the firmware left pingpong 0's autorefresh at every
   second TE (0x80000002), so a frame reached the panel at most every 33.3 ms. `s9autorefresh=1` (now in the everyday entry) makes it
   every TE: home page swipes 16.1 -> 23.8 frames/s, latched median 33.5 -> 16.8 ms. Settings' scroll didn't change (8.5-13/s
   either way): it is render-bound, so that is where the next gain is.
   **2026-12-16 (scroll5-12): Settings 6.5-11 -> 8.8-16.4 frames/s with the CPU frame boost, now in the everyday entry.**
   - `ps` reads 0 CPU for every process here; `s9-cputop.patch` (`s9cputop=<s>`, off by default) logs the processes that used the
     most CPU each <s> seconds from the kernel's own accounting (entry `xnu-ios27-cputop`).
   - The Mac's side of a test was taking half the phone: diagnosticd (the syslog stream) 120-200 % of a core, afcd (crash copies)
     ~90 %, kernel_task ~100 %, and both daemons stayed busy after the stream ended. `PAIR=0` (timed-run.sh) skips pair-watch.sh
     for performance runs; with it, kernel_task falls to ~20 %. (scroll6/7 measured with the load; scroll8 on are clean.)
   - Neither CPU nor GPU was saturated (scroll8: 3-5.5 of 8 cores, GPU 30-72 % busy): a frame is a serial chain, CoreAnimation
     encodes, the plugin's encode/scheduler threads submit, the GPU runs ~60-65 ms, the flip latches ~10 ms, and the render
     server starts the next frame from the last one's completed handler (NativeBridgeMetalFrontend.mm:2882, early handlers were
     reverted for blur). Spread over so many threads, no core passed the load governor's step-up point, so the big cluster sat at
     825 MHz through every Settings scroll.
   - GPU clock is not the limit: s9gpuminlevel=7 (scroll9) changed nothing. CPU clock is: s9cpugov=0 (scroll10) 9.0-15.3/s.
   - `s9cpuboost=<ms>` (Sdm845Thermal.cpp): both clusters at the top while NativeLegacyDisplay validates swaps and <ms> after,
     applied every 100 ms tick. scroll11 (300 ms): 8.8-16.4/s, clusters back at 300/825 MHz within ~3 s of the last frame; the
     10 s s9therm lines say how long each cluster was boosted. In `xnu-ios27-user` since 2026-12-16.
   - tu-debug=nocb,sysmem (scroll12, Turnip renders every pass in system memory): drew the same (screenshots match), 10.6-16.9/s,
     within the run-to-run noise; left off.
   - Next (GPU time per frame, ~46 M SP cycles, about 15 home-screen frames): metal2vulkan gives every pipeline Turnip's
     rasterization-order flag (FLUSH_PER_OVERLAP on every draw; pipeline/graphics.rs:1064) and stores DontCare attachments
     (render_target.rs:445, no Turnip driver fact). Both are plugin changes, so they need a GPU bundle copy to #30 (ask first).
   - Built, not on the phone: bridge patch `0041-raster-order-and-dont-care-switches.patch` (UniXNU/drivers/AdrenoMetal/bridge/patches,
     listed in build-adreno-metal-bridge.py) with boot-args `m2v-rasterorder=lean` (env M2V_RASTER_ORDER: the flag only on pipelines
     that fetch; the fragment-output library name carries it, after a review found shared GPL output libraries would drop it from a
     fetching pipeline) and `m2v-dontcare=discard` (env M2V_DONT_CARE). Both off by default. Staged by build-gpu-plugin-ios.py in
     `out/gpu-24B156-0041/` (trust bundle from devtools; the ALS module still has to be chained before a payload). Review notes: lean
     only helps GMEM passes (sysmem passes keep FLUSH_PER_OVERLAP_AND_OVERWRITE from the color/input feedback loop); discard saves tile
     stores, not SP cycles; the new runtime id restarts shader priming once, so compare off/on after a warm-up boot.
   - Measured on the phone 2026-12-16 (g41warm/base/lean/dc, PAIR=0, same bundle 0041, entries xnu-ios27-user/-lean/-dontcare): no
     change. Settings rounds base 8.9-16.1/s, lean 9.5-16.5, dontcare 9.6-15.8; SP busy per Settings frame ~46 M cycles in all three;
     no faults. The counters say what the time is: SP alu only ~29 % of SP busy, TP outputs ~16 M texels a frame (6-7 screens), 40 %
     of TP L1 requests miss, ~2 compute dispatches a frame. Texture-fetch bound, not ALU or ordering: suspected linear (IOSurface /
     in-place) textures sampled by the blur/material passes. Both switches stay off; bundle 0041 stays on #30 (same default behaviour).
   - Not texture fetch either (texture-layout review: the lock screen fetches more texels per frame than Settings yet costs less;
     stall_tp ~5 % of SP busy). `s9gpusp=2` (Sdm845GpuProbe.cpp, entry xnu-ios27-spset2) swaps in a second set of SP counters; spset1
     per Settings frame: gm_load ~0.02 M, icl1_miss ~0, non_exec 32 M of 46 M busy (69 %), fs_full_alu 190 M vs fs_half_alu 28 M,
     fs_tex 6.7 M, fs_cflow 20 M. Lead: metal2vulkan holds every Metal `half` widened in f32 and rounds each result back
     (QuantizeForm, crates/metal2vulkan/src/spirv/builder/module.rs:216), so CoreAnimation's half shaders run as full-precision ALU
     plus conversions, in full registers (fewer waves, latency not hidden). Design review (2026-12-16): Turnip already folds
     that conversion pair away, so half maths runs as plain f32; the lever is real fp16. Translator patch
     `0042-relaxed-half-switch.patch` (HalfChainPolicy::Relaxed; bridge env M2V_HALF=relaxed from boot-arg `m2v-half=relaxed`;
     PrimeShaders.h buildId gets "-half-relaxed") decorates half add/sub/mul, MulAdd steps and one-op functions RelaxedPrecision.
     Divide and remainder are left out (review: 16-bit `a*rcp(b)` flushes for divisors past 2^14). 186 filtered metal2vulkan tests
     pass (`cargo test -p metal2vulkan --lib` in the translator repo, nightly); the full lib suite (2026-12-17) passes 3,358
     and fails 5, all on the pin's own fixture `engine/vertex_fetch_reach` (absent from the inventory, golden-hash and printout
     tables: every golden-hash cell of the other fixtures is unchanged, so default output is the same) and the missing LLVM 21
     llvm-as. Staged in `out/gpu-24B156-0042/` (trust `7e6de342…`, rebuilt 2026-12-17 with the archive switch below; ALS bundle + 0042 module, pinned in the profile;
     S9CodeRanges-24B156-gpu-0042.bin, 3,823 files); payload built with it; test entry `xnu-ios27-half` (user + `m2v-half=relaxed
     s9gpusp=2`, 1,006 chars). Copied to #30 2026-12-17.
   - **half1 (2026-12-17, entry xnu-ios27-half, PAIR=0): fp16 works but doesn't speed anything up.** Over the whole run against
     spset1: fs_half_alu 19.9 G → 72.4 G, fs_full_alu 133.3 G → 81.8 G (half/full 0.15 → 0.89), so the decoration reaches Turnip and
     the A630 runs those ops in half registers. But SP busy 46.6 G → 45.2 G (-3 %), non_exec unchanged, GPU time per frame unchanged
     (s9direct ~50 ms mean, 84 ms max) and frames/s unchanged (Settings 9.5-15.5/s vs 10.0-15.5/s, home 20.0 vs 20.2/s). Screenshots
     are correct (no precision artifacts). SP busy is only ~55 % of the GPU's core cycles (46 G of 84 G), so the frame's GPU time is
     not fragment ALU: next look at the other ~45 % (CP/VFD/RB/LRZ counters, the per-pass breakdown of a Settings frame, and
     the GPU idle time between passes). `m2v-half=relaxed` stays off.
   - **gputime1 / sh0a / ddr1 (2026-12-17): the frame is ~36 M cycles of real GPU work, and no clock or bus setting shortens it.**
     Sdm845GpuProbe now logs two more counter groups every 10 s ("s9gpu: perf cp": busy, busy with the core idle, SQE idle, sync /
     PM4 wait-for-idle / system wait-for-idle / pipe-out stalls; "s9gpu: perf rbbm": GPU busy, COM, VBIF, UCHE busy) and the driver's
     job times ("s9gpu: jobs" and up to 16 "slow job" rows: native_adreno_job_time / native_adreno_slow_jobs). Entry
     `xnu-ios27-gputime` (+ `gpu-timeline=1`, which gave no CP-timed jobs: the ring's stamps didn't come back, status not 31).
     In the Settings windows the governor holds 626-682 MHz, the GPU is busy 62-74 % of the time, ~54 ms per frame (one job >33 ms
     per frame), of which the CP waits for idle 76-78 %, UCHE is busy 85 % and VBIF 46-48 %. With spset1's ~46 M SP cycles a frame
     (two SPs) the shader cores are busy most of that, 69 % of it with no instruction issuing: latency-bound waves, ~15 screens of
     texel fetches a frame. Ruled out since: the memory NoC (`s9gpush0=1`, entry `xnu-ios27-sh0`, cmd-db SH0 at 0x5003c unit
     4,000,000 width 64, voted; BW_TABLE accepted, 13.2-15.6/s, same busy), and DDR not following the vote (`s9ddrtest=1`, entry
     `xnu-ios27-ddrtest`: a 16 MB CPU copy runs 3.6-3.8 GB/s at bus level 1 and 7.1-8.7 GB/s at bus level 5, so DDR does scale).
     Earlier: GPU clock (scroll9), CPU clock (helps a little, boosted now), fp16 (half1), raster order / DontCare (0041), sysmem
     (scroll12). What's left is less work a frame: the blur materials (Settings' split view sidebar and bars) are the likely bulk;
     Accessibility's Reduce Transparency turns them off (a preference on #30, so ask first), else a lower render scale.
   - **rt1 (2026-12-17, the owner's yes): Reduce Transparency is not the lever.** Turned on through Settings over the dev shell
     (`s9open -u 'prefs:root=ACCESSIBILITY&path=DISPLAY_AND_TEXT'`, then an `s9hid swipe` across the switch: a tap doesn't flip a
     switch; screenshots `m4-ios27-rtset-*.png`), then the gputime entry: Settings 10.5-16.5/s (rounds 2-3 15.1-16.5 against
     11.5-15.6 in gputime1), home 22.4/s (19.5). But GPU cycles per frame are the same, ~35 M (rt1 5,440 M over 156 jobs >33 ms in
     its busiest 10 s, gputime1 4,662 M over 131): the gain is the GPU kept busier (78-80 % against 68-70 %), within what run-to-run
     noise has given before. So the blur materials are not the bulk of a frame. **#30 keeps Reduce Transparency on (the owner: "Leave it on").**
     What the ~35 M cycles are is the open question: a per-pass breakdown of one Settings frame (Turnip's pass trace,
     `gpu-trace=1` events 36/37/44 from the render server) is the next measurement.
   - **passes1 (2026-12-17, entry `xnu-ios27-passes`: gputime with the plugin's `diag=1`; `TRACE=1 PAIR=0 experiments/scroll/run.sh`
     fetches backboardd's `m2v/frames.trace` before the end; `experiments/scroll/passes.py` decodes it):** 19,348 Turnip passes, none
     lost. Settings 10.1-15.8/s, home 21.2/s (diag=1 costs little). **A Settings frame is six full-screen 1440 x 2960 GMEM passes,
     ~44 ms of GPU time, then ~15-23 ms idle:** in order 21.5 ms (15 draws, a 5-instruction no-texture shader), 9.0 (~116 draws, the
     cells and text, 113 instr / 6 tex), 9.5 (3 draws, 869 instr / 10 tex: the materials), 2.3, 1.3, 0.6. Small passes (icons,
     glyphs, 49x49 to 157x62) are 3 % of the time. Each full-screen pass has three colour attachments (type 16 records): the
     BGRA8 IOSurface (load, store), and Core Animation's RGBA16Float and R32Float scratch targets (dontcare, dontcare: tile-only
     on Apple GPUs). On the A630's 1 MB GMEM that's 16 B a pixel, ~65 bins a pass.
   - **The first pass is a fixed ~21.4 ms whatever it draws** (745f9a43: median 21.39 ms over 591 passes, 3-15 draws; other
     shaders in the same slot 21.4-21.5 ms; also 21.40 ms when it starts back-to-back with no idle before it, so not a power-collapse
     wake). 21.4 ms is what loading and storing all three attachments (32 B a pixel, ~136 MB) would take at ~6.4 GB/s; the cause is
     not proven. Next ways in: (a) Turnip's per-attachment load/store choice for that pass (needs a new bundle: ask first), (b) a lower
     render resolution through the DPU's scalers (`dpu-letterbox-w/-h`, HANDOFF.md "Scaling"): 1080 x 2220 (540 x 1110 points,
     1.8x fewer pixels) or 720 x 1480 (360 x 740 points, 4x fewer), each scaled up to the panel. That changes iOS's screen size, so
     iOS may re-lay out the home screen and rewrite its MobileGestalt cache: ask first.
     Read in metal2vulkan since (`clear_reach.rs`, `dont_care_loads`): a memoryless DontCare colour becomes a Clear, a DontCare
     store stores nothing, so the scratch targets shouldn't cost memory traffic and the 32 B/px guess is unlikely unless Turnip
     stores them anyway. What the first pass spends 21 ms on is still open; (a) is how to see it.
   - **r1080a/b (2026-12-17, the owner's yes; entry `xnu-ios27-r1080`, gputime's args without gpu-timeline=1 plus
     `dpu-letterbox-w=1080 dpu-letterbox-h=2220`): the cost is per pixel.** iOS draws 1080 x 2220 (540 x 1110 points, the phone
     layout: Settings without its sidebar) and the QSEED3 scalers fill the panel ("s9lb: 1080 x 2220 onto 1440 x 2960 at row 0",
     let go 0). iOS took the new size with no MobileGestalt reset. Settings **23.7-30.7/s** (rt1 at 1440 x 2960: 10.5-16.5), home
     pages 24.4-25.5/s (22.4); 0.56x the pixels gave ~2x the frame rate. The owner's point: Android drives 1440 x 2960 on this GPU
     with no trouble, so the full-size path wastes per-pixel work; this is a measurement, not the fix. Suspects, per pixel: linear
     uncompressed targets (pass flags 2; Android renders UBWC, which the DPU scans out), and 16 B a pixel of GMEM (Core Animation's
     RGBA16F + R32F scratch) making ~65 bins a full-screen pass. Both are Turnip / metal2vulkan work, so a new GPU bundle (ask before
     copying it to #30).
     - Screenshots of a letterboxed surface were black (r1080a): `snapshotTake` wanted the surface the boot memory's size. Fixed in
       GopFramebuffer's NativeLegacyDisplay.cpp (UniXNU submodule, uncommitted): the shot copies a smaller surface into the boot
       memory's top left, unscaled, so fb-shot.sh's picture is the top-left 540 x 1110 of its 720 x 1480 (step 2).
     - iOS may have re-laid out the home screen for the smaller size; the next 1440 x 2960 boot may move it back.
     - Read since (no phone): UBWC is configured in the GPU (`s9gpuubwc`, default on), but the frame's target is an imported
       IOSurface, so Turnip renders it linear. Loading and storing it isn't the per-pixel cost, though: pass 6488 loads and stores
       the whole 1440 x 2960 target in 0.61 ms. Fill rate fits better: the fixed ~21 ms first pass is 15 draws of a 5-instruction
       shader with three colour targets bound (BGRA8 + RGBA16F + R32F, 16 B a pixel); if those draws are near full screen and every
       target is written, that's ~64 Mpx at the A630's multi-target rate (~3 Gpx/s), ~21 ms, and it scales with pixels as r1080
       showed. To check: whether Turnip writes targets the fragment shader doesn't output (its render-components masks), and the
       draws' screen area (a per-draw trace in Turnip). Both need a new bundle.
   - **gpu bundle 0043 (2026-12-17, built and staged, not on #30):** the owner said start on the per-pixel cost. Turnip already
     enables only the colour outputs a fragment shader writes (tu_shader.cc, SP/RB_PS_OUTPUT_MASK), so a target is written only if
     Core Animation's translated shader writes it. New `UniXNU/patches/mesa/turnip-pass-samples.patch` (last in
     scripts/data/adreno-compiler-inputs.json): each pass's timestamp slot also takes the RB's sample counter before and after the pass
     (A6XX RB_SAMPLE_COUNTER_BASE + ZPASS_DONE, as the autotuner does), and tu_pass_rec (72 -> 80 bytes) gains the fragments drawn,
     the GMEM bins (vsc.tile_count) and the most colour outputs a fragment shader of the pass writes. The plugin's reader
     (NativeBridgeMetalFrontend.mm PassRec) puts them in type 13's t2 and cpu1; `experiments/scroll/passes.py` prints Mfrag/pass,
     Gfrag/s, bins and outputs. Built: `scripts/build-turnip-darwin.py --target ios27` (the plugin build reuses a built Turnip, so this
     step is needed after a Mesa change), then `build-adreno-metal-plugin.py --target ios27` (Turnip source id `cab94f37…`), staged by
     `build-gpu-plugin-ios.py out/als-24B156/owner-trust.bundle out/gpu-24B156-0043` (trust `45116e2c…`) and
     `s9-code-ranges.py` → `out/gpu-24B156-0043/S9CodeRanges-24B156-gpu-0043.bin`. All of it is inert without diag=1.
     To use: copy to #30 (ask), pin `45116e2c…` in the profile, rebuild the payload with `--trust-cache
     ../unixnu-s9plus/out/gpu-24B156-0043/owner-trust.bundle`, run `TRACE=1 PAIR=0 experiments/scroll/run.sh NAME xnu-ios27-passes`
     with CODE_RANGES for 0043. Rollback: `G=out/gpu-24B156-0042/root experiments/gpu0041/put.sh` and the 0042 pin.
     (`scripts/save-turnip-gmem-patch.py` is stale: it assumes its patch is last, and isn't; don't use it.)
   - **passes2 (2026-12-17, the owner's yes: 0043 copied to #30 by put.sh in `m4-ios27-put0043`, all 6 files equal; profile pins
     `45116e2c…`; payload built with it; scripts' CODE_RANGES now 0043):** Settings 9.5-14.4/s, home 22.1/s (as before).
     - **The shaders write one colour output** in 3,771 of 3,924 full-screen passes (2 in 153): Core Animation's RGBA16F and R32F
       targets are bound but almost never written. So the "three targets written" idea is wrong.
     - **Each full-screen pass is 69 GMEM bins** (the unused targets still take 12 of the 16 B a pixel). scroll12 (sysmem, where
       unused targets cost nothing) measured the same, so the bins aren't the main cost either.
     - **The sample counter read 0 on every pass** (ZPASS_DONE around tu_cmd_render, A6XX): no fragment counts. Probably the counter
       needs depth/occlusion state these passes don't have; not chased.
     - **The slow pass (745f9a43, 5-instruction shader) doesn't scale with its draws:** 1 draw 9.8 ms, 3 draws 13.8, 11-15 draws
       21.3-21.4 (flat). One trivial draw costing ~9 ms is ~10x below this GPU's full-screen fill rate, while a 5-draw pass of a
       24-instruction shader over the same target and bins takes 0.6 ms. Next: GPU timestamps around each draw of that pass (in
       sysmem, so a draw isn't replayed per bin) with each draw's viewport and scissor, to find the expensive draw and what it
       covers. That is another bundle (0044): ask before copying.
   - **draws1 (2026-12-17, gpu bundle 0044 on #30 with the owner's yes "Yes, build and copy"; trust `e947bfa2…` pinned; payload and
     scripts' CODE_RANGES 0044):** `UniXNU/patches/mesa/turnip-draw-times.patch` (last in the list) times each of the first 31 draws
     of every pass of 1 Mpx or more: wait-for-idle + always-on counter before and after the draw, CP_MEM_TO_MEM adds the difference
     per draw over all bins. The plugin writes type 23 records; `experiments/scroll/draws.py` decodes them. (Type 23's idx is
     overwritten by tracePush, so its fs outputs/GPR/waves field is lost; move it if needed.) Scroll 8.4-14.2/s, home 20.3/s (the
     idles slow the timed passes: the slow pass is 25 ms instead of 21.4).
     - **The slow pass (fs 745f9a43) is 15 draws of one 6-vertex quad** (two triangles) with viewport (0, 2960, 1440, -2960),
       scissor the full screen, the 5-instruction / 0-texture shader, blend off, write mask f, 1 sample, no depth. The timed draws
       add up to 21 of its 25 ms, so loads, stores and bin setup are small.
     - **Draws 0-5 cost 2.8-3.4 ms each, draws 6-14 0.24-0.9 ms.** The small ones are ~3.5 µs a bin (the wait overhead × 69 bins),
       so draws 6-14 are small rectangles. Draws 0-5 cover large areas: even if each covers the full 4.26 Mpx, they fill at
       ~1.5 Gpx/s (~2.3 px a clock), several times below the Adreno 630's fill rate for a no-blend, no-texture shader. So the waste
       is per pixel in the RB/GMEM path, not in the shaders or the draw count.
     - Next, to separate the driver from Core Animation: a stand-alone Vulkan fill-rate test on the phone (one full-screen solid
       quad into a 1440 x 2960 BGRA8 target, GMEM and sysmem, 1 vs 3 attachments), timed the same way. If it also fills at
       ~1.5 Gpx/s, the cause is in Turnip's or the kernel's RB/CCU/GMEM setup; if it is fast, it is in what CA's pass sets up.
   - **fill1-fill4 (2026-12-17, the owner's yes "Yes, build and run it"): the cause is the MRT count.** `experiments/fill/s9fill.cpp`
     (built, signed with adrenoprobed's AGXDeviceUserClient grant, trusted and code-ranged by `experiments/fill/build.sh`; copied to
     /private/var/tmp in the boot, run, deleted) fills a 1440 x 2960 BGRA8 target with k full-screen constant-colour triangles and
     times them with Vulkan timestamps. It must load Turnip by its addon-mount path
     (/System/Library/Extensions/NativeAdrenoMetal.bundle/libvulkan_freedreno.dylib): the sandbox refuses an mmap from
     /private/var/ngpu (fill1). Per full-screen draw, GMEM (sysmem similar):
     - 1 target: 0.42 ms, ~10 Gpx/s (sysmem 5.7-6 linear, 9.4 optimal);
     - CA's 3 targets (BGRA8 + RGBA16F + R32F, the shader writes only 0): 2.69 ms, 1.6 Gpx/s, linear or optimal;
     - the same with write mask 0 on targets 1-2: 1.6 (no help); targets 1-2 VK_ATTACHMENT_UNUSED: 3.6; three BGRA8 targets: 3.6;
     - 3 attachments in the pass but the subpass referencing only target 0: 10.1 Gpx/s.
     So the RB pays for every one of SP/RB_PS_MRT_CNTL.mrt targets per fragment, written or not, more for wide formats.
   - **The fix, gpu bundle 0045 (built and staged, not on #30):** `UniXNU/patches/mesa/turnip-fs-mrt-count.patch` (last in the list):
     tu6_emit_blend caps .mrt at one past the highest FRAG_RESULT_DATAn the fragment shader writes (tu_fs_mrt_count; A6XX only; not
     with dual-source blending; >= 1 with alpha to coverage), at pipeline build and again for dynamic blend when the FS changes
     (TU_CMD_DIRTY_FS). `out/gpu-24B156-0045` (trust `4d059e16…`, code ranges `S9CodeRanges-24B156-gpu-0045.bin`) also keeps 0043's
     and 0044's telemetry. `out/fill-24B156` is s9fill on top of 0045 (trust `1d505942…`, pinned; the last payload built uses it).
     To test: rebuild the payload with 0044's trust (`e947bfa2…`, still pinned) for the copy boot, copy 0045 with put.sh (ask),
     then boot the fill payload with `CODE_RANGES=out/fill-24B156/S9CodeRanges-24B156-fill.bin`, run s9fill (att3 should be ~10 Gpx/s)
     and the scroll test. Rollback: put.sh with out/gpu-24B156-0044/root.
     (Two Turnip-patch build traps: the plugin build reuses a built Turnip, so run build-turnip-darwin.py first; and `diff -u`
     exits 1, so don't chain the patch-list append after it with &&.)
   - **0045 on #30 (2026-12-17, the owner's yes "Yes, copy and test"; `m4-ios27-put0045`, all files equal; trust `4d059e16…` pinned
     and the last payload built uses it; scripts' CODE_RANGES 0045).** fill5 (s9fill on 0045): the fix works in Vulkan: CA's
     3-target setup fills at 9.6-10 Gpx/s in GMEM (was 1.58) and 5.5-5.7 in sysmem (was 1.62), the pixels right.
     **But Settings didn't speed up:** mrt1 (xnu-ios27-gputime) 10.9-15.4/s, home 22.5/s; mrt2 (xnu-ios27-passes, TRACE=1) shows
     the slow pass's draws 0-5 still 2.8-3.4 ms each, unchanged. So the cap doesn't reach CA's draws. Turnip does re-emit the blend
     state at a GPL fast link (metal2vulkan links four libraries per pipeline, `pipeline/libraries.rs`; parse_libraries, then
     compile_shaders copies the library shaders, then emit_state) and in the draw-time path (TU_CMD_DIRTY_FS), so the likely reason
     is that the 5-instruction shader writes a target above 0 (e.g. the RGBA16F or R32F one, read back later in the pass through
     metal2vulkan's local-read framebuffer fetch), which keeps the count at 2-3. Not yet confirmed: the draw records don't hold
     the FS's output locations (and type 23's misc is lost to tracePush's idx). Next: a bundle (0046, ask) whose draw records carry
     the FS output-location mask, the colour attachment map, the blend attachment count and the MRT count emitted; then a fix
     aimed at what it shows (e.g. remap so the written target is MRT 0, or skip MRTs the FS doesn't write below the highest).
   - **0046 on #30 (2026-12-17, the owner's yes "Yes, build and copy"; `m4-ios27-put0046`, all files equal; trust `e2d883b5…`
     pinned; scripts' CODE_RANGES 0046; the last payload built trusts 0046).** Turnip patch `turnip-draw-outputs.patch` (diagnostic):
     each timed draw also records the FS's written locations, the blend attachment count, write enables, the location map, whether
     the blend draw state came from the pipeline, and what tu6_emit_blend put in that draw state (a note table keyed by the draw
     state's address); the frontend writes it as type 24, `experiments/scroll/draws.py` prints it. **outs1** (xnu-ios27-passes,
     TRACE=1; Settings 7.9-13.8/s, home 22.0): every draw of the slow pass (fs 745f9a43) writes only location 0, location map
     identity, 3 attachments, blend from the pipeline, and that draw state's MRT_CNTL = 3 with the FS cap *unknown*.
     **Cause:** metal2vulkan links each pipeline from four graphics pipeline libraries; the fragment-output library emits the blend
     draw state with no fragment shader (no cap), then tu_pipeline_builder_emit_state marks the blend state as emitted (`remove`,
     made "dynamic"), so the linked pipeline's EMIT_STATE(blend) is false and it keeps the library's 3-target state.
   - **The fix, gpu bundle 0047 (built and staged, not on #30):** `turnip-fs-mrt-count-gpl.patch` keeps the blend state (`keep`)
     when a pipeline emits it without its fragment shader (A6XX), so the link emits it again with the cap. Trust `e10189ba…`
     pinned. To test: boot on the 0046 payload (`./unixnu build payload ... --trust-cache .../gpu-24B156-0046/owner-trust.bundle`,
     CODE_RANGES 0046's bin), `G=out/gpu-24B156-0047/root ./experiments/gpu0041/put.sh`, `--end`; rebuild the payload with 0047's
     trust, point the run.sh CODE_RANGES at 0047, `TRACE=1 PAIR=0 ./experiments/scroll/run.sh NAME xnu-ios27-passes` and check
     draws.py shows MRT_CNTL 1 and draws 0-5 well under 2.8 ms. Rollback: put 0046 back.
   - **0047 on #30 (2026-12-17, the owner's yes "Yes, copy and test"; `m4-ios27-put0047`, all files equal; scripts' CODE_RANGES
     0047; the last payload built trusts 0047). The fix works.** gpl1 (xnu-ios27-passes, TRACE=1): the one-target fills now have
     MRT_CNTL 1 (the location-1 shader 9010fbb2 gets 2), fs 745f9a43's pass median 24.9 → 9.2 ms (its draws 0-5 2.8 → 0.56 ms,
     ~7.6 Gpx/s), and that pass group's GPU time 12.7 → 5.5 s; Settings and the Today view draw correctly (screenshots). gpl2
     (xnu-ios27-gputime, no per-draw timing): **Settings 12.4-19.9 frames/s** (rounds 2-3 18.0-19.9; 0045 was 10.9-15.4), home 22.8.
     What's left per Settings frame (gpl1, 145-155 s): six full-screen GMEM passes of 69 bins, ~46 ms of GPU time in all, GPU
     ~70% busy: 3d06040d 14.0 ms (109 draws, ~7.5k draw-bin replays), c8deeb2a 10.8 (869-instruction shader), 745f9a43 9.2,
     fbf8604f 7.4, 13155fd2 2.5, b6d06ae4 1.7. Metal-side, attachment 0 (BGRA8) is loaded and stored and attachments 1 (RGBA16F)
     and 2 (R32F) are don't-care scratch, so memory traffic is target 0 only; the three targets' 16 B/px in GMEM is what makes 69
     bins. Next candidates: whether target 2 (R32F) is ever written (no draw in the traced passes writes location 2; if never, it
     needn't take GMEM and the bins drop to ~52), the per-bin cost of the 109-draw pass, and the c8deeb2a shader.
   - **GMEM bins (2026-12-17, the owner's "Yes, look into it").** gpl1's type 24: no traced draw writes location 2, and 2,710 of
     2,839 fully traced passes write only location 0 (103 write 0 and 1); the location map is identity. So in most passes the
     RGBA16F and R32F targets are DontCare in, never written, DontCare out, yet take 12 of 16 B/px of GMEM: 69 bins where 18
     would do, and each draw replays per bin. metal2vulkan can't drop them (it opens these passes inline at the first draw,
     `render/inline_first.rs`, so the attachments are fixed before it sees the draws; it uses VkRenderPass, not dynamic
     rendering). Turnip can: it records the draws, then renders bins at vkCmdEndRenderPass2; what draw_cs recorded (draws, tile
     loads, MRT GMEM bases) names GMEM offsets, not the tiling, and tile stores are built at the end.
   - **gpu bundle 0048 (built and staged, not on #30):** `turnip-gmem-drop-unwritten.patch`: each draw notes the colour
     attachments below its blend draw state's MRT count (the note table of turnip-draw-outputs.patch); at vkCmdEndRenderPass2 an
     attachment not loaded, cleared, stored, resolved or noted is left out of GMEM in a per-command-buffer copy of the pass and
     framebuffer (relaid out, tiling recomputed) when every kept attachment keeps its offset. Blocked by a clear in the pass, an
     FS reading an input attachment (new tu_shader `fs.reads_input_attachments`), an un-noted MRT count, resolves, FDM, more than
     one subpass. Trust `bbfc6a5e…` pinned. To test: boot on the 0047 payload (CODE_RANGES 0047's bin), `put.sh` 0048, `--end`;
     payload with 0048's trust, run.sh CODE_RANGES → 0048; `TRACE=1 ... xnu-ios27-passes` (passes.py: bins should read ~18 for
     the 1-output passes) and a clean `xnu-ios27-gputime` run; check the screenshots for corruption (a wrong drop shows as garbage
     in target 0). Rollback: put 0047 back.
   - **0048 on #30 (2026-12-17, "Yes, copy and test"; put0048 all copies match).** drop1 (`xnu-ios27-passes`): still 69 bins,
     same pass times, Settings 10.9-17.0/s (noise). metal2vulkan stores Metal's DontCare as STORE on Turnip unless
     `m2v-dontcare=discard` (render_target.rs:445), so the scratch targets count as stored. New entry `xnu-ios27-passes-dc`
     (passes + discard): drop2 still 69 bins, Settings 11.0-14.6/s, screens fine. So the drop gives up for another reason.
   - **gpu bundle 0049 (staged, not on #30):** 0048 plus a trace byte saying why the drop gave up (tu_pass_rec.pad → type 13
     cpu1 >> 24; `passes.py` prints "GMEM drop outcome"): blocked by clear / input attachment / un-noted MRT count, the last
     colour attachment's load/store/clear/written bits, or the check that failed. Trust `5ff1e97d…` pinned. The payload on the
     Mac is 0048's (to boot for the copy); test with `TRACE=1 ... xnu-ios27-passes-dc` after a payload with 0049's trust.
   - **0049 on #30 (2026-12-17, "Yes, copy and test").** drop3 (`xnu-ios27-passes-dc`): of 892 full-screen GMEM passes, 594
     were blocked because an FS reads an input attachment (Core Animation's programmable blending reads target 0) and 298 had
     the scratch target cleared (load CLEAR). Still 69 bins; Settings 9.5-15.8/s.
   - **gpu bundle 0050 (staged, not on #30):** the drop now allows both. The GMEM input attachment descriptors' line offset is
     the tile width, so tu_emit_input_attachments notes them and the drop rewrites it for the new tiling (input attachments
     themselves are never dropped; layers > 1 blocks). Each GMEM clear at the subpass start sits behind a CP_NOP header
     (tu_cs_patchable_start), and a dropped attachment's clear is skipped. Everything else that reads the tiling runs at
     render time (bin size, VSC, tile loads/stores). This is the first bundle where a drop can actually happen, so check the
     screenshots. Trust `ee8fa83c…` pinned; the Mac's payload is 0049's (boot for the copy).
   - **0050 on #30 (2026-12-17, "Yes, copy and test").** drop4: no faults, screens fine, still 69 bins, Settings 11.3-16.2/s.
     Outcome: 747 passes "nothing to drop (last colour: cleared)", 152 "(loaded+stored)". The cause: metal2vulkan declares every
     colour target as a subpass input (programmable blending), and the drop never dropped an input attachment.
   - **gpu bundle 0051 (staged, not on #30):** tu_shader records which input attachments the FS really reads
     (`fs.input_attachments_read`, from the GMEM-workaround lowering in build_bindless); the pass ORs them per draw
     (`rp.gmem_inputs_read`) and only those are kept. Trust `5153c7a4…` pinned; the Mac's payload is 0050's.
   - **0051 on #30 (2026-12-17, "Yes, copy and test"). The drop works but corrupts one view.** drop5: 648 full-screen passes
     dropped, 336 blocked (un-noted MRT count: passes 3d06040d and fbf8604f). Four pass types now 18 bins: 745f9a43 9.2 → 5.5 ms,
     13155fd2 2.4 → 1.2, b539c7e6 1.65 → 0.64, c8deeb2a 10.6 → 9.3; GPU time in passes 6.9 → 6.45 s per 10 s. Settings
     11.8-17.1/s, home 21.8 (noise-level gain: the frame waits on 3d06040d/fbf8604f too). No faults; Settings draws right, but
     the Today view's News widget loses its header and footer to black along a sheared, stair-step edge
     (`out/logs/m4-ios27-drop5-scroll-home-end.png` vs drop4's): a mask read with the wrong pitch, suspected the repatched GMEM
     input attachment descriptors. **#30 holds 0051 now; roll back with 0047 or replace with 0052.**
   - **gpu bundle 0052 (staged, not on #30):** 0051, but a pass whose shaders read an input attachment is never dropped
     (blocked bit 2). Tells whether the input pitch was the cause; keeps the drops that don't need it. Trust `24672546…`
     pinned; the Mac's payload is 0051's.
   - **0052 on #30 (2026-12-17, "Yes, copy and test"; replaces 0051).** drop6 (`xnu-ios27-passes-dc`): the News widget and
     Settings draw right again, so the corruption came from dropping in passes that read input attachments (the repatched
     GMEM input descriptors; not yet understood). 335 full-screen passes dropped (745f9a43 9.2 → 5.4 ms, b6d06ae4 18 bins),
     665 blocked. drop7 (`xnu-ios27-dontcare`, clean, no trace): Settings 12.9/15.1/16.5/17.4/18.7/20.0 frames/s, home 24.3, no
     faults; gpl2 on 0047 was 12.4-19.9, home 22.8: a small gain, near the run-to-run noise.
   - The drop needs `m2v-dontcare=discard`, which the everyday entry `xnu-ios27-user` doesn't set; without it 0052 behaves as
     0047. Next for bins: the input-reading passes (3d06040d, c8deeb2a, fbf8604f, 13155fd2: ~70 % of the GPU time) need the
     input descriptor problem understood: where else the tile pitch reaches an input read (e.g. the sysmem/GMEM descriptor pair
     or a draw-state re-emit), checked on the News widget.
   - **Input passes, what was checked (2026-12-17, "Yes, look into it").** Every colour target is also a subpass input and a
     colour attachment, so tu_render_pass_patch_input_gmem marks them all feedback loops: every input descriptor reads GMEM
     (TILE6_2, line offset = tile0.width × cpp), and that is the only place the tile size reaches a draw; the GMEM draw-state
     group is emitted once per subpass, nothing re-emits it, and bin size, window offset, VSC and tile loads/stores are set at
     render time. No second dependency found by reading.
   - **gpu bundle 0053 (staged, not on #30):** 0052 plus boot-arg `m2v-gmemdrop=N` (plugin → env TU_GMEM_DROP_INPUTS): 0
     default as 0052, 1 input passes drop (as 0051), 3 they drop without the descriptor repatch, 4 only full-screen input passes
     drop (the widgets render into small surfaces). Trace outcome 15 = dropped in an input pass. Entries
     `xnu-ios27-passes-in4/-in3/-in1`. Plan: in4 first (if the News widget is right, the big passes drop: the speed-up); then
     in3 vs in1 says whether the repatch matters. Trust `2a6cc313…` pinned; the Mac's payload is 0052's.
   - **0053 on #30 (2026-12-17, "Yes, copy and test").** in4 (`xnu-ios27-passes-in4`): News widget and Settings draw right,
     no faults. The full-screen input passes now drop: c8deeb2a 10.6 → 9.3 ms and 13155fd2 2.5 → 1.3 at 18 bins (outcome:
     323 dropped, 319 dropped reading inputs, 332 un-noted). So 0051's corruption is in the small (widget-sized) input passes;
     in3/in1 not run. Settings 11.5-16.9/s, home 19.8 (trace run). The two biggest passes, 3d06040d (35 %) and fbf8604f (18 %),
     read "un-noted MRT count": the note table was indexed by the address's low bits, so pipelines' blend states, each at the
     same offset of its own buffer, evicted each other.
   - **gpu bundle 0054 (staged, not on #30):** the table slot hashes the whole address (65536 slots), each pipeline keeps its
     blend note (`tu_pipeline::blend_note_plus1`, copied from GPL libraries), and the bound pipeline's note is used when its
     blend state is bound (`tu_cmd_blend_note`). Trust `24e4d2e9…` pinned; the Mac's payload is 0053's. Test: in4 trace (big
     passes 18 bins? screens?), then a clean timing with an entry that sets m2v-dontcare=discard m2v-gmemdrop=4.
   - **0054 on #30 (2026-12-17, "Yes, copy and test").** in4b (trace): fbf8604f now drops, 7.2 → 2.9 ms at 18 bins; outcome
     543 dropped reading inputs, 365 dropped, 184 nothing to drop (3d06040d: its scratch targets are loaded and stored, so it
     really needs them; 69 bins stays). GPU time in full-screen passes 6.7 → 6.0 s per 10 s (0052 trace → 0054). Screens right.
     gd1 (new entry `xnu-ios27-gmemdrop` = everyday + m2v-dontcare=discard m2v-gmemdrop=4, no trace): **Settings 12.6 / 18.7 /
     20.3 / 19.9 / 19.7 / 19.3 frames/s, home 21.7**, no faults, News widget right (0047's gpl2: 12.4 / 15.4 / 18.0 / 19.5 / 19.2
     / 19.9, home 22.8). Better mid-run, same ceiling near 20/s: the rest of a frame is now 3d06040d (13.7 ms) and c8deeb2a
     (9.3 ms, an 869-instruction shader), and maybe the CPU side.
   - Not yet: the drop is off in `xnu-ios27-user` (needs both boot-args); small input passes still corrupt when dropped
     (in1/in3 would say why).
   - **Everyday entry (2026-12-17, "Yes, turn it on"): turned on, then back off.** user-gd (`xnu-ios27-user` + the two args,
     0054): Settings 13.6 / 15.0 / 19.0 / 19.4 / 20.1 / 20.5, home 21.4, no faults, but the Calendar and Weather widgets had
     their tops cut off in black along a stair-step edge (0051's kind of damage). gd1, the same arguments, had drawn them right,
     so it is intermittent. Small passes drop in every mode-4 run (49x49, 64x32, 157x62 … hundreds per 10 s) and all small
     passes together cost ~4 % of GPU time, so **gpu bundle 0055** adds mode 5 (`m2v-gmemdrop=5`, entry
     `xnu-ios27-gmemdrop5`): only full-screen passes drop (blocked bit 32 "small pass"). Staged, trust `35268519…` pinned, not on
     #30. To check it: several home-end screenshots in a row, since one clean run proved nothing for mode 4.
   - **0055 on #30 (2026-12-17, "Yes, copy and test").** Mode 5, three boots, all screens right (widgets, News, Settings), no
     faults: in5 (trace) no small pass drops, full-screen outcome 453 dropped reading inputs, 306 dropped, 154 nothing to drop
     (3d06040d); GPU time in passes 5.3 s per 10 s. **gd5a: Settings 13.4 / 15.9 / 20.1 / 20.2 / 20.6 / 20.9, home 22.9; gd5b:
     13.3 / 14.5 / 17.8 / 18.1 / 19.4 / 19.1, home 21.2.** So the speed of mode 4 without its small passes. Three clean runs
     against mode 4's one bad run in four is a good sign, not proof. (A zsh `set -- $run` slip first booted
     xnu-ios27-daily-gpu three times; saved as m4-ios27-base-*: widgets right, Settings 6-13/s.) 
   - **Mode 5 is in `xnu-ios27-user` (2026-12-18, "Yes, turn it on").** user-gd5: Settings 13.6 / 16.4 / 18.1 / 18.7 / 20.3 /
     19.5, home 21.7, widgets, News and Settings right, no faults. INSTALL.md says so. Four of four mode 5 boots clean so far.
     The remaining frame cost is 3d06040d (13.8 ms, stores its scratch; 69 bins) and c8deeb2a (9.2 ms, 869-instruction shader).
   - **The two passes (2026-12-18, "Speed up the two passes").** draws.py on in5: 3d06040d's 31 timed draws (of ~109) sum to
     only 2.4 of its 13.9 ms; the rest is per-bin replay and memory traffic at 69 bins. Its last target (R32F) is loaded and
     stored but no draw writes it (9010fbb2 writes location 1, the others location 0), so its GMEM and its load are waste.
     c8deeb2a: draw 0 (fs c8deeb2a, 869 instructions, 10 texture fetches) is 5.8 of its 9.0 ms, scissored to the 556-pixel
     Settings sidebar: about 280 Mpx/s, near the ALU limit, so it needs a shorter shader, not fewer bins.
   - **gpu bundle 0056 (staged, not on #30):** mode 6 (`m2v-gmemdrop=6`, entries `xnu-ios27-gmemdrop6` and
     `xnu-ios27-passes-in6`): mode 5 plus a colour attachment that is loaded, never written and not read as an input leaves
     GMEM too, its load behind a patchable CP_NOP like the clears. Expect 3d06040d at ~52 bins. Trust `d5d9685c…` pinned; the
     Mac's payload is 0055's. A Mac restart on 2026-12-18 cleared the scratch copy the patch was diffed from and left
     turnip-gmem-drop-unwritten.patch with headers only; it was rebuilt from HEAD + the earlier patches vs .cache/mesa-work,
     and build-turnip-darwin.py's identity check passes.
   - **0056 on #30 (2026-12-18, "Yes, copy and test"): mode 6 changes nothing for 3d06040d.** in6: its passes now read
     "offset moved" (173): with R32F gone the GMEM is shared out again by bytes per pixel, so the kept RGBA16F target's offset
     (4 B x pixels per bin) moves, and the MRT bases, loads, clears and input descriptors recorded in draw_cs name the old one.
     Still 69 bins, 13.9 ms. Screens right in all three boots, no faults; gd6a Settings 13.2-21.2, home 24.1; gd6b 13.5-20.1,
     home 25.0 (mode 5 level). Getting 3d06040d to ~52 bins means patching those recorded offsets (tu_attachment_gmem_offset's
     users: MRT/ZS bases, load and clear blits, resolves, GMEM input descriptors). The everyday entry stays on mode 5.
   - **gpu bundle 0057 (staged, not on #30; "Patch GMEM offsets"): mode 7** (`m2v-gmemdrop=7`, entries `xnu-ios27-gmemdrop7`,
     `xnu-ios27-passes-in7`). Rather than rewrite offsets after the fact (the MRT bases go through a batched register
     builder), tu_gmem_drop_predict decides at vkCmdBeginRenderPass2, before anything is recorded: a full-screen one-subpass
     pass that left a colour attachment alone (no draw wrote it, no clear, no input read) its last 4 uses begins with it out
     of GMEM and unloaded. tu_gmem_predict_end keeps that history per VkRenderPass (512 slots, hashed); if the guess was
     wrong the pass renders in sysmem (use_sysmem_rendering: "GMEM drop prediction failed") and its history restarts. Trace
     outcomes 16 "PREDICTED drop", 17 "prediction failed (sysmem)". Trust `3e1eecc9…` pinned; the Mac's payload is 0056's.
     `experiments/scroll/regen-drop-patch.py` now rewrites the patch from .cache/mesa-work with no scratch copy.
   - **0057 on #30 (2026-12-18, "Yes, copy and test"): mode 7 works.** in7: 3d06040d 69 → **51 bins, 13.9 → 8.6 ms**; 186
     "PREDICTED drop", no failed prediction in the window; GPU time in passes 6.0 → 5.4 s per 10 s. Three boots, screens right
     (widgets, News, Settings), no faults. gd7a: Settings 13.3 / 16.0 / 18.0 / 19.5 / 19.4 / 19.3, home 24.7; gd7b: 15.1 /
     18.4 / 18.8 / 19.4 / 18.6 / 19.9, home 25.0 (mode 5: home 21-23). Settings still stops near 20/s although the GPU now
     has headroom, so its ceiling is probably no longer the GPU (CPU side: the app or the render server); c8deeb2a (9.2 ms)
     is now the biggest pass.
   - **Mode 7 in `xnu-ios27-user` (2026-12-18, "Yes, switch it").** Check boot user-gd7: Settings 14.4 / 19.1 / 18.6 / 20.1 /
     20.2 / 19.8, home 26.1; widgets, News and Settings drew right; no faults; phone back in Lineage, S9Diag, unrooted.
   - **Where Settings' ~20/s ceiling is (2026-12-18, cpu7, prof1-3).** cpu7 (`xnu-ios27-cputop7`, everyday entry + `s9cputop=5`):
     through every Settings scroll the phone used ~1.7-2.3 of its 8 cores, and backboardd (the render server, which also runs the
     GPU plugin and Turnip) ~100-117 % of one; Preferences ~35 %. So the ceiling is CPU in backboardd, not the GPU.
     - `s9-prof.patch` (new, last in the series; `s9prof=<process>`, entry `xnu-ios27-prof`, which leaves out `exec-log=1` and
       `s9dispoff=3` for the 1024-byte cap): at each interrupt a core takes while running that process, the interrupted user PC
       (or, in the kernel, its entry site); every 5 s each busy thread's CPU share and the 32 most sampled PCs with their
       regions. `experiments/scroll/prof.py KLOG [FIRST-LAST]` names them (shared cache via dsc-symbolize.py, which now also reads
       the arm64e cache; the plugin via its dSYM; Turnip via the unstripped build). prof1 panicked (a 64 KiB `Z_NOFAIL` kalloc);
       prof2 sampled the saved user state from a thread every 5 ms, which keeps the last kernel entry's PC and so over-counted
       page-faulting memset/memmove; prof3 is the interrupt version. Samples come only from each core's own interrupts (no
       cross-core SGIs here), so shares compare within a thread, not between threads.
     - Threads (CPU time, prof2/prof3): `native-metal-encode` ~55-65 %, `com.apple.coreanimation` ~20-29 %,
       `metal2vulkan-scheduler` ~10 %; together about one core, no thread saturated: a serial chain, ~50 ms CPU per frame.
     - prof3, Settings windows 28-36, the render thread's samples: ~30 % in dyld `findClosestDefinedSymbol` (dladdr), ~23 %
       `posix_madvise` in the kernel (libmalloc giving large frees back), the rest mach_msg/cvwait/HitTestTree. The dladdr is
       the plugin's `familyForCaller` (NativeBridgeMetalFrontend.mm), which hooks `supportsFamily:` and called dladdr on every
       call to see if RenderBox asked. `native-metal-prime` also scans directories (getattrlistbulk, fstatat) during scrolls.
     - **gpu bundle 0058 (on #30 since 2026-12-18, "Yes, copy and test"):** `familyForCaller` answers from a 64-slot table of
       call sites (one dladdr per site). Trust 7acdd6f4; payloads build with `out/gpu-24B156-0058/owner-trust.bundle`, runs use
       its CODE_RANGES. user58 (everyday entry): Settings 15.0 / 17.6 / 20.4 / 19.5 / 21.1 / 21.5, home 25.6 (user-gd7: 14.4-20.2,
       26.1), screens right. prof58: no dladdr samples left; the render thread's CPU 21-29 % -> 14-19 %; the encode thread
       unchanged at ~55-63 %, now most of the chain. It took too few interrupts to be read (~200 samples in 45 s), so the
       sampler now also arms a 1 ms local timer on a core running the process (`s9profms=`, prof59).
       Still open: madvise churn (render thread ~11 % of samples), the prime thread's directory scans (fstatat, getattrlistbulk).
     - prof59 (sampler with the 1 ms local timer, ~4,000 samples per 5 s): the encode thread's samples are ~30 % `posix_madvise`
       in the kernel (libmalloc returning large frees), ~28 % memmove, ~15 % `pthread_cond_broadcast`, plus page faults in
       memset and `RenderLowering::assemble`. The biggest memmove (~12 %) was Turnip's `tu_CmdBindPipeline` copying
       `pipeline->program` (struct tu_program_state, 10,096 bytes) into the command buffer on every bind.
     - **gpu bundle 0059 (on #30 since 2026-12-18):** `patches/mesa/turnip-program-pointer.patch` (29th in
       scripts/data/adreno-compiler-inputs.json): `cmd->state.program` points at the pipeline's struct, read with
       `tu_cmd_program()` (an all-zero `tu_no_program` before any bind). Also has 0058's fix. Trust 7572513f pinned.
       user59/user59b: Settings 13.6/18.1/17.9/20.6/21.6/22.3 and 13.6/15.2/17.0/19.4/20.4/21.6, home 21.3 and 23.9
       (median 30.7/26.0 ms; both have one ~0.6 s stall, as 0058 had a 0.44 s one). Screens right. prof59b: the encode
       thread's user-space memmove fell from 593 to 252 samples, but its share stayed ~55-65 %, so no fps change beyond
       noise. Next: the madvise churn (~11 % of all backboardd samples); finding which frees cause it needs more than
       the one LR s9prof keeps (a frame-pointer walk).
     - **Stack walks (prof60):** s9-prof.patch now keeps each sample's user return addresses too (up to 12 frames through the
       frame pointers; the walk translates each frame record with `mmu_uvtop`, AT S1E0R, and reads it through the physical map,
       so it can't fault in the interrupt) and prints each window's 24 most sampled stacks. `prof.py KLOG 30-36 --callers
       posix_madvise` sums them as call chains. Settings 13.8/16.6/19.7/21.0/20.3/20.4, home 22.1 with it on.
       Of the encode thread's madvise, 596 samples are the free of each pass's `Box<RenderLowering>` at the end of
       `RenderLowering::end_pass` (render.rs:6363, through xzone's `free_block_to_small_chunk`); Core Animation's own
       (`HitTestTree::append_layer_node` reallocs, `shape_union`, `enqueue_command_stream`) is the rest.
     - **gpu bundle 0060 (on #30 since 2026-12-18):** bridge patch `0043-reuse-render-lowering-boxes.patch`
       (build-adreno-metal-bridge.py's list): `SpareLowerings`, a device's spare boxes (up to 4), which `end_pass` gives its
       box back to and the next encoder writes its lowering into. Has 0059's Turnip patch. Trust 700de018 pinned. A new
       bridge patch changes the runtime id that keys the shader cache, so the phone primes its shaders again after the copy.
       user60/user60b: Settings 13.8/17.8/20.9/20.4/19.7/19.9 and 13.9/18.0/21.5/22.2/21.2/20.1, home 21.0 and 24.0 (one ~0.6 s
       stall each, as before). Screens right. prof60b: `end_pass` is gone from madvise's callers; the encode thread's madvise
       samples fell from ~91 to ~37 per window, and its share from 57-65 % to 51-61 %. Core Animation's own madvise (hit-test
       reallocs, shape unions) is what's left. Frame rates moved within noise: the encode thread is still about one core.
     - prof60b, encode thread now: `pthread_cond_broadcast` from `encodeThread` ~10 % (it woke the draining render thread after
       every batch), memmove ~8 % (part is `OwnedRecording::grow_one` reallocs in `inline_splits::Kept::draw`), madvise ~5 %,
       per-pass framebuffer creation's page faults (`made_framebuffer`) ~1.4 %.
     - **gpu bundle 0061 (on #30 since 2026-12-18; copies need no yes since then, the owner's "go ahead and stop asking"):** `EncodeThread::wakeAt` in drivers/AdrenoMetal/NativeBridgeMetalFrontend.mm: a
       drain names the batch serial it waits for, and the encode thread wakes the drains only when `done` reaches the lowest such
       serial, not after every batch. Has 0060. Trust a4604428 pinned. No bridge patch, so no shader re-prime.
       user61/user61b: Settings 16.0/18.9/20.6/19.8/21.2/21.2 and 14.7/16.1/19.2/20.6/19.9/20.6, home 24.1 and 25.3 (prof61
       home 25.2; 0060 had 21.0/24.0/21.6). Screens right (user61b's home shot is a mixed capture, sheared mid-frame; the other
       two are clean). prof61: `psynch_cvbroad` is gone from the encode thread's top costs; what's left there is memmove ~5 %,
       madvise ~4 %, mach_msg ~3.5 %, xzone tiny mallocs ~2 %, page-fault memmove/memset ~3.5 %.
   - **Big cores (2026-12-19, wake1-4): the largest scroll gain so far.** The kernel is built for equal cores (no `__AMP__`, one
     pset), and `choose_processor` took the lowest-numbered idle one, so CPUs 0-3 (1.77 GHz) went first; realtime threads always
     took CPU 0, idle or not. Two new kernel patches, last in the series, both on by default:
     - `s9-big-cores.patch` (`s9big=<mask>`, default 0xf0, 0 = off): priority 31 and up takes an idle big core first, lower an idle
       small one, realtime an idle big one, then any idle one; a running thread leaves a small core when a big one is idle (at
       the latest at its quantum's end; sched_clutch's `thread_avoid_processor`).
     - `s9-idle-wfe.patch` (`s9idlewfe=0` = off): an idle core waits in WFE with its `cpu_signal` word in the exclusive monitor, so
       another core's write wakes it at once instead of at the next 1 ms poll. WFI as before while the screen is dark.
     - Settings' six scroll windows, frames/s, and their mean (bundle 0066 throughout); home pages last:
       user66 (before) 15.2 15.4 20.0 21.2 21.9 20.4, **19.0**, home 23.6;
       wake1 (wakes only, `xnu-ios27-nobig`) 13.8 16.9 17.9 19.1 19.3 20.0, **17.8**, home 24.9;
       wake4 (big cores only, `xnu-ios27-nowfe`) 14.7 20.4 25.0 23.7 23.3 23.8, **21.8**, home 23.8;
       wake2 (both) 19.6 26.5 27.9 28.3 28.7 27.4, **26.4**, home 25.4; wake3 (both) 18.1 24.3 19.3 24.7 27.2 27.3, **23.5**, home 26.2.
       The median frame is now ~33 ms (two refreshes). One run each for wake1 and wake4, so what the wakes add is likely, not proved.
     - No thermal cap (71.6 C at most in wake2, 69.3 in user66); screens right. The home screen hardly moved.
     - `s9poll:` lines now give how long cross-core signals waited (deferred signals aren't timed). Signals to busy cores waited
       ~2.1 ms, because a running core only looks when it takes an interrupt. `s9-busy-poll.patch` (`s9busypoll=<us>`, default
       500, 0 = off; setPop() caps a running core's timer) brought that to ~0.35 ms. No frame-rate change: wake6 17.3 23.2 25.8
       24.9 26.3 23.1, **23.4**, home 26.5. Kept for the shorter preemption delay.
     - **The frame boost held both clusters at the top whenever the app icons' home page was lit** (wake5: the big cores averaged
       2765 MHz and the hottest sensor 72.5 C for 11 minutes). The Clock icon's second hand redraws 10 times a second and
       `s9cpuboost=` took any swap for scrolling. Sdm845Thermal.cpp now drops the boost when drawing stays under 14 swaps a second
       for 2 s; new drawing after a 0.5 s pause still boosts at once. wake7 (home page lit, final kernel): no boost, 825 MHz.
       wake7 ran 1378 s: hottest sensor 49-60 C after the first 5 minutes, four dark/lit cycles, SpringBoard and backboardd never
       restarted, no panic. Lit, idle cores now cap ~10,000 pops a second (2,700-5,600 in sleep1); the battery cost isn't measured.
       Not from the big-core patches: gps3 (2026-12-19, before them) already redrew 7 times a second.
   - **Touched pages only (2026-12-21): a GPU submission went from 3.8 ms to 0.2 ms.** prof9 (below) showed 3.7 of the 3.8 ms was
     cache cleaning: the A630 isn't IO-coherent and iPadOS 27's `sys_dcache_flush` is only a barrier, so the driver cleaned every
     imported surface (~36, 16 MB) at every submission and again at every completion.
     - `s9-take-touched.patch` (last in the series) adds `s9_pmap_take_touched()`: which pages had a CPU access since the last call,
       from the pmap's referenced bit, cleared under the PVH lock with every mapping made to fault. Wired and kernel mappings count as
       always touched. The modified bit is left to the VM.
     - `drivers/Adreno740` in UniXNU (`NativeAdrenoMemory::maintainTouched`) asks through the hook `native_adreno_take_touched`, which
       Sdm845GpuProbe.cpp sets; `s9touch=0` leaves it out and every page is cleaned as before. Host test: test_maintenance.
     - Settings' six windows, mean, home: touch1 20.1 28.7 28.8 28.5 28.3 28.0, **27.1**, home 31.6; ref1 (read-only images too)
       17.5 26.1 26.9 27.5 25.4 28.1, **25.3**, home 29.3; before (wake6) **23.4**, home 26.5. One run each.
     - Audit (`xnu-ios27-touchaudit`, `s9touchaudit=32`; refaudit2): of 398,234 skipped pages compared with DRAM, 0 held a lost
       CPU write and 0 an old copy; 45 "raced", the check's own reads against the GPU. The audit slows scrolling, so don't time it.
     - reflong1 (final kernel, 1381 s, five app opens): SpringBoard 33 and backboardd 68 never restarted, no panic, no GPU hang or
       fault, app pictures right, heat as in wake7 (hottest sensor 55-62 C on average after 9 minutes). Its last line says "0 apps"
       because that `s9open -l` never reached the phone (no exec in the klog; the calls around it worked).
     - Logs: `s9gpu: submits N s` (each phase's time per submission) and `s9gpu: touched N s`.
     - The new touch1/touch2 logs overwrote some of the finger-touch runs' of 2026-12-02 in out/logs (same names).
   - `prof.py KLOG FIRST-LAST --bins` (prof9): the busiest thread's whole profile by function, since s9-prof.patch now prints every
     sample by 64 bytes of code. The encode thread (~19 ms a frame) is flat: 68 % metal2vulkan (the top function 6.5 %), 14.5 %
     Turnip, 7 % memmove/memset, 5 % malloc. No single fix is left there.
   - **What limits a Settings frame now (2026-12-21, trace2): the GPU, ~30 ms a frame.** `experiments/scroll/chain.py` (new) lines the
     render server's command buffers up from a frames.trace. Recorded with `TRACE=1 ... xnu-ios27-passes-in7` (the everyday settings
     plus diag=1), 160-170 s: interval 33.4 ms, CoreAnimation 2.7, encode to submit 17.4, submit to complete 34.3; the GPU 80 % busy,
     29.8 ms of passes a frame, 28 frames/s.
     - Frames already overlap: the next one starts ~22 ms before the last completes. So the plugin's comment that the render server
       waits for the completed handler (`earlyOn`), and the "serial chain" above, don't hold for iOS 27 now; the early handlers
       wouldn't help. (QuartzCore has IOMobileFramebuffer swap waits, probably its pacing; not traced.)
     - (Per-pass times before gpu bundle 0067, below, which takes 7 ms off 3d06040d.)
     - Going past ~33 frames/s needs GPU time off. Per frame: c8deeb2a 9.3 ms (its first draw 5.8: 869 instructions over the 556-pixel
       sidebar), 3d06040d 8.7 (112 draws, 51 bins), 745f9a43 5.4, fbf8604f 2.9, 13155fd2 1.1. Then the encode thread, for 60.
     - The picture is linear (no UBWC), and every pass loads and stores it. How much that costs is **not known**: an earlier version of
       this note ruled it out because b6d06ae4 takes 0.62 ms, but Turnip skips the load and store of tiles nothing draws into
       (cond_load_allowed / cond_store_allowed), and a full 34 MB load plus store in 0.62 ms is beyond this memory's bandwidth.
     - `xnu-ios27-passes` predates `m2v-dontcare=discard m2v-gmemdrop=7` and shows ~44 ms a frame (trace1): use `-in7`.
   - **gpu bundle 0067, on #30 and in the everyday entry (2026-12-21): 3d06040d renders untiled, Settings ~9 % faster.**
     `patches/mesa/turnip-sysmem-many-draws.patch`: a pass of TU_SYSMEM_DRAWS (64) or more draws over more than 32 bins, whose
     attachments all have memory, renders in system memory. `m2v-gmemdrop=8` = mode 7 + this rule (no new boot-arg: the line is
     at 1015 of 1024 bytes). Put 7 back to turn it off.
     - Why: m4-ios27-sm7 (`xnu-ios27-passes-sm7`, tu-debug=nocb,sysmem) had 3d06040d at 1.56 ms against 8.65 in 51 bins. scroll12
       measured no gain on 2026-12-16 because the three-target cost (0047) then hid it. The other big passes stay tiled even there:
       their scratch targets are transient. Turnip's own chooser (auto7, tu-debug=nocb) picks GMEM for all of them.
     - in8 (diag=1): 3d06040d 1.54 ms, GPU time in passes 8.06 → 6.01 s per 10 s, ~22.6 ms a frame, submit to complete 34 → 26 ms.
       The timed draws idle the GPU once per draw and bin, so a tiled pass looks dearer in a trace than it is.
     - Clean runs, alternating, frames/s (six Settings windows; home):
       gd8a 22.9 28.8 29.0 28.9 30.2 33.7 (mean 28.9); 32.3 | base8a 19.6 27.6 28.8 27.9 29.2 29.9 (27.2); 33.6
       gd8b 23.1 32.6 33.7 28.5 29.0 29.9 (29.5); 31.6 | base8b 17.9 27.2 28.4 28.3 28.9 28.5 (26.5); 33.7
       So Settings +2.4 (9 %), home no gain (32.0 against 33.7, two runs each). Screens right, 0 faults, 0 hangs.
     - Why not more: at 60 Hz a frame takes one refresh or two, and 22.6 ms of GPU still takes two. One refresh needs the GPU and the
       encode thread (15.6 ms in in8) both under 16.7 ms. Next: c8deeb2a (9.0 ms), 745f9a43 (5.5; its draws 0-5 are full-screen fills of
       ~0.43 ms each).
     - `stage.sh` now extends gps2's trust bundle (TRUST=), so s9gps and s9loc stay admitted.
     - gd8long (everyday entry, 1380 s): SpringBoard 33 and backboardd 68 never restarted, 0 faults, 0 hangs, no panic; Settings, Notes,
       Safari, Maps and the lock screen drawn right. The clean-clone boot (m4-ios27-clone2) was made before this patch.
   - **The glass shader, c8deeb2a (2026-12-21, gpu bundle 0068 on #30): no cheap fix found.** `turnip-shader-dump.patch` (TU_SHADER_DUMP,
     set by `m2v-shaderdump=1` in the render server only; off otherwise) saves fragment shaders of 200+ instructions and all SPIR-V;
     `SHADERS=1 experiments/scroll/run.sh NAME xnu-ios27-shaderdump` fetches and deletes them, `experiments/scroll/ir3dis.c` reads them.
     - Its 869 instructions are per pixel; the 715-instruction preamble (once per draw) is not in that count. 357 of the 869 are nops:
       wait slots after dependent maths, in small blocks the scheduler can't fill. By block, the plain inside of the sidebar runs
       roughly 330, reading the backdrop 3 times; 23 full registers.
     - **16-bit half arithmetic (`m2v-half=relaxed`, tested again): off.** half2 (trace): the shader grows to 970 instructions (68
       conversions instead of 37), still 23 registers, pass 9.0 → 9.4 ms. Clean, mean of six Settings windows: 32-bit 28.9 29.5 29.4
       28.1 29.9 30.4 (29.4), 16-bit 30.9 29.2 28.3 27.8 (29.0); home 30.3 and 29.8. The first 16-bit run alone looked like a gain.
     - n8a, h8b and n8b are not results: they started before Lineage was ready after an interrupted series, and never booted iOS.
     - What is left for this pass: fewer nops (merging branches so ir3 can interleave), or drawing the glass less often. Neither tried.
   - **Background processes aren't in the way (cputop8, `xnu-ios27-cputop7`):** while scrolling 1.3-3.5 of 8 cores are used. StocksWidget
     only ran hard shortly after boot. watchdogd, spaceattribution, aonsensed and seputil exit 0 and are restarted every ~10 s,
     watchdogd at ~1.5 % of a core. That run: Settings 22.1 26.9 28.3 28.5 28.9 30.1, mean 27.5, home 27.7.
   - Boot-args are capped at 1024 bytes: xnu-ios27-sysmem was 1023 characters (scroll12's tu-debug token at the very end), so keep
     test entries short (drop s9cputop/s9govlog) before adding switches.
   - StocksWidget ran at ~95 % of a core in most runs before 2026-12-21 (see cputop8 above); ReportCrash shows up in most runs.
3. **g5n's backboardd abort** (after the hang test). The widgets also go blank after a backboardd restart, and `DMLastMigrationResults` says
   `success: false` (other migrators).
4. **Wi-Fi through Settings (2026-12-21, `s9wifi=7`, in `xnu-ios27-user`): works: the owner joined their own network from Settings on 2026-12-22 (uw7), with internet.** This replaces the
   `wifi.conf` route (`s9wifi=6`, `make-wifi-conf.py`, `s9net`), which is no longer needed.
   - **Parts:** `package/Sdm845Wifi.cpp` "Stage 7" is the station (one thread owns the chip: power, scans kept by BSSID, WPA2-PSK/CCMP or open
     joins, leave, link loss). `package/Sdm845WifiNet.cpp` is iOS's side, adapted from sheng's WifiNet.cpp: `en0`, the Apple80211 ioctls and
     events, the registry entries. `S9Wifi.h` is between them. iOS's own DHCP client configures `en0`.
   - **`wlan` node** in `star2qlte.dts` (exported as `/arm-io/wlan`): launchd starts wifid only when it's there. Without `s9wifi=7` the kernel takes
     it out again. **`/chosen/mac-address-wifi0`** is set before launchd, for Settings' Wi-Fi row.
   - **en0's address** is locally administered, made from the chip ID through SHA-1, and set in the chip (`cur_etheraddr`).
   - **IONetworkingFamily is no longer a kext root:** Sdm845WifiNet.cpp has its own IONetworkStack (configd's InterfaceNamer opens it), and
     its IONetworkInterface has the family's class name.
   - **24B156's scan record is 2280 bytes,** not 24A446's 1164: the element area doubled, then a UUID, a time and flags. The first 0x8c bytes are
     the same (IO80211's `__addScanResultToList`, `__dispatchAsyncScanEvent`).
   - **Kernel `__DATA` is full:** new globals pushed it into a retained segment ("Native __DATA overlaps a retained segment"), so Bluetooth's
     16 KiB receive ring is allocated now.
   - **uw1, uw2:** wifid starts with launchd and stays up, reads the state, and scans about every 5 s (2.2 s each, 4-6 access points on both bands).
     Refused with EOPNOTSUPP: get 57 96 97 115 207 346 353 386 387 390 423, set 25 365 389 473 481 483 485.
   - **The handshake code** passes `experiments/wifi-host/handshake.py`, which runs it on the Mac against a made-up access point: published
     vectors, the four messages, repeats, a replay, a wrong key, group and pairwise rekeys. uw3 booted that build.
   - **Settings' Wi-Fi row** needed this #30's MobileGestalt cache reset (uw4, approved). A fresh install doesn't, since the property is there at
     its first boot.
   - **The owner's first try (uw4) never reached the driver:** the touchscreen had registered two 15 ms touches in 20 minutes (item on touch:
     `s9touch` lines in the kernel log). `type-on-phone.sh` types a line from the Mac's keyboard into the phone's focused field, unseen.
   - **Made-up networks (2026-12-22, wfake1-wfake8, entry `xnu-ios27-wifi-fake`, `s9wlfake=7`; `experiments/wifi-fake.sh`)** found five faults
     that a real join would have met next. All are fixed:
     1. iOS never heard how a join ended: the event is 540 bytes, and XNU refuses kernel events over MLEN (`s9-kev-large.patch`, now 2 KB).
     2. The row said "Not Connected" after a join: wifid holds a WPA network's link-up until the join-done event, so that one goes last.
     3. With a saved network, scans stopped for good ("autojoin is busy"): auto-join's scan of the cache (type 3) needs a scan-done event too.
     4. Auto-join threw every result out as too old: the record's time at 0x8d0 is CLOCK_MONOTONIC_RAW in ns, and CoreWiFi's age is now less that.
     5. Auto-join called -40 dBm "LowRSSI": wifid's threshold starts at +7 until get 106 (version, min, max, threshold) answers.
     Also, a signal change is event 39 (link quality, 592 bytes), not event 4, which wifid takes for a new connection.
   - **Seen working there:** the password sheet, "Failed to join", joined with "No Internet", joining by itself after a boot, Forget, the switch off and
     on. iOS asks for WPA2 on mixed WPA2/WPA3 networks by itself.
   - **uw7 (2026-12-22), the owner's own WPA2/WPA3 network, password typed by them:** joined 2.6 s after the request (4-way handshake done, 0 bad
     MICs), address from the router, 124,000 frames in within two minutes, 0 dropped in and 26 out, and Apple's connectivity test page answered.
     An earlier try there ended as "wrong key" (message 2 unanswered).
   - **WPA3-only networks mislead:** iOS lists them, takes the password, then says "Password required for ... This network requires a password to
     join." and never asks the driver. The owner hit that first and thinks they had picked an MLO (Wi-Fi 7) network; one network in range was
     WPA3-only. Not confirmed from a log. Networks this driver can't join are now left out of the scan results (`s9wl_can_join`;
     `s9wifiall=1` lists them): built, not tested.
   - **The link dropped every ~60 s and rejoined (uw10-uw12): FIXED in uw13 (2026-12-22),** one join held for 390 s, the whole run. wifid left with
     "Not Primary Interface" (1005). The driver refused request 564 (0x234, `Apple80211FilterMonitoringEvent`, 33 bytes: which events the client
     wants); wifid's `WiFiDeviceScheduleWithQueue` gives up on any such error, just before it opens its SystemConfiguration store, so it never
     learned the interface's address and its 60 s "routable" timer always fired. `kEventFilter` in Sdm845WifiNet.cpp now accepts it.
     Any request wifid makes in that routine has to succeed: look for "exiting, Error: found" in its log. uw14 held one join for 15.5 minutes.
   - Settings' sidebar said "Not Connected" after the first real join. Probably the same cause: uw13's Settings didn't show it.
     **Joining by itself after a restart works on the real network too (uw8).**
   - **Safari works (m4-ios27-uw16, 2026-12-22):** example.com and a full Wikipedia article (images, layout, scrolling) load, and still did after a
     restart of iOS with no reset in between. The owner allowed the exception in 3. Three separate things were in the way:
     1. `/System/Cryptexes/OS` led nowhere: fixed by `cryptexView()` (three bindfs mounts, needs the empty folders
        `/private/var/ngpu/preboot/Cryptexes/OS/{System,usr}` on #30; `s9cryptexview=0` turns it off).
     2. LaunchServices' database had no records for the helpers. The run request `lsreset <debug.s9boot>` in
        `/private/var/s9dev/run/mgreset` moves it aside (then kill lsd). **Didn't last:** the records were gone after each restart.
        Cause (iOS's saved logs of uw11 and uw12: "Marking container at /private/preboot/Cryptexes/OS/System/ for removal"): at the first start
        after a reboot, `_LSServerCleanEphemeralMobileContainersForFirstBoot` drops every volume other than root, preboot, system data and user
        data, with its records. The cryptexView mounts looked like a volume of their own. `s9-ls-root-fsid.patch` now gives lsd preboot's fsid for
        files in them. **Proven in uw16:** one lsreset, then a restart, and the records were still there.
     3. AMFI's launch constraints refuse the three helpers ("Constraint not matched"; the trust cache gives them category 4). Probably because
        SystemOS is a plain volume here, not a grafted cryptex. `exec-waive=@@` lets those three start; the trust cache still checks them.
        Only `xnu-ios27-user` passes it (its arguments
        are now 1023 characters, the most that fit). Still refused, on purpose: `com.apple.Safari.SearchHelper` (address-bar suggestions, probably).
     A screenshot of a busy page could come out slanted: `native_legacy_direct_snapshot` paired one frame's surface with the next one's row bytes.
     Fixed in NativeLegacyDisplay.cpp (the stride is kept per slot); the panel itself takes address and stride together.
     Then: the AppOS cryptex (141-08824-252.dmg, 16 MB) isn't installed, so launchd reports webbookmarksd, SafariBookmarksSyncAgent,
     passwordbreachd and webinspectord missing under /System/Cryptexes/App.
   - Limits: no WPA3 (the firmware has no SAE), no WPA1/WEP or TKIP group keys, no roaming (`roam_off`), polled with no interrupts.
   - `experiments/wifi-ui.sh` is the test script. Settings' network list shows names, so it keeps only the top of that page.
5. **A package manager:** not started. It needs downloads (ask first, giving names, sources and sizes), and every binary in a trust bundle.

## How a test runs

- `cd unixnu-s9plus && KEEP=1 CLEAN=0 CODE_RANGES=$PWD/out/gpu-24B156/S9CodeRanges-24B156-gpu-csfix.bin ENTRY=<entry> USB=1 ./timed-run.sh <name>`,
  as its own background command (it always exits 1). Then wait for the dev shell: `until ./dev-ssh.sh true; do sleep 10; done`.
- Logs: `s9klog`, and `s9log -l info -t N` (filter out Wi-Fi lines). `./dev-ssh.sh --reboot <entry>` chains a boot, and `./dev-ssh.sh --end`
  ends the run. Test boots need no approval.
- Run syslogs are written as `out/logs/<name>.syslog.txt`. All runs up to g5w were gzipped on 2026-12-07, so use `zgrep` on those.
- If a run exits before Lineage is back, remove `/cache/uboot/uboot.env` and `/cache/uboot/test/` by hand (as root). Afterwards
  `adb unroot` (with the S9's `-s` serial from AGENTS.md). The phone was left rooted once this session, so check `id -u`.
- **The build chain:**
  - Kernel: `XNU_KERNEL_CHAINED_FIXUPS=1 ./unixnu build kernel --os ios-27.2.1-24B156`.
  - Payload: `./unixnu build payload … --trust-cache ../unixnu-s9plus/out/gpu-24B156/owner-trust.bundle`.
  - If a failed compile leaves the libpthread step short of `vm_map.o` symbols, rebuild that object.
  - For a plugin, Turnip or devtools change:
    1. Rebuild with `build-turnip-darwin.py --target ios27`, `build-adreno-metal-plugin.py --target ios27` or `build-devtools-ios.py`.
    2. Run `build-gpu-plugin-ios.py`.
    3. Re-pin the bundle SHA-256s in `profile.toml`.
    4. Rebuild the manifest (images mounted!).
    5. Rebuild the payload.
    6. Copy `out/gpu-24B156/root` to `/private/var/ngpu` (an approved kind of #30 write), and check the hashes.
  - The current gpu bundle is `2dc837ff…` (2026-12-12, cs-refused Turnip). The ones before it: `a8c21ac3…` in `out/gpu-24B156/before-csfix/`,
    `e504a7f9…` in `out/gpu-24B156/before-bgra/`.
  - For an approved #30 copy of the tools and plugin: `experiments/bgra/put-new.sh` inside a boot (stages, renames into place, reads back
    and compares), then end the boot; `AFTER='…' experiments/bgra/loop.sh` runs it at the end of a watched boot.

## Approvals so far (#30 writes)

- The Metal plugin into `/private/var/ngpu` (most recently gpu bundle 0043, 2026-12-17, pass telemetry; 0042, 2026-12-17; 0041, 2026-12-16; before that `2dc837ff…`, 2026-12-12, and `a8c21ac3…`, 2026-12-11).
- The s9 dev tools into `/private/var/s9dev/bin` (most recently `s9hid` and `s9frames`, 2026-12-12).
- The Wi-Fi firmware.
- The staged apps.
- The migration plist change.
- Reduce Transparency on, through Settings (2026-12-17, "Yes, test it"; kept on: "Leave it on").

**Not yet:** `wifi.conf` and `s9net`. Ask before any other #30 write.

## Housekeeping done 2026-12-07

- **Deleted on the Mac:** 21 old #30 images in `out/root-copy/`. They were the 8.6 GB #30 from before the relayout, and the docs say so where they
  named them. `orig-24B156.img` and `out/relayout/` are kept. Also deleted: UniXNU's old `ios-27.2.1-24B156-ref` build tree.
- **Gzipped:** the run syslogs.
- **Result:** the external drive went from 399 GB used to 282 GB.
- **the Linux PC:** the S9 trees are gone (on purpose). Its 64 GB swapfile `~/swap/swapfile` only served Soong builds; the owner can
  `sudo rm` it.

## Git

- **2026-12-26: all finished work is committed locally** (the owner's yes); nothing has been pushed. UniXNU's branch `s9plus-ios27` is at `6a5d8f1`, and its
  submodules Adreno740 `928d221`, AdrenoMetal `67988f9`, ArmCpu `3fe093d` and GopFramebuffer `e00a2c7` are on branches of the same name.
- A clone needs those five from this Mac: the public UniXNU repositories don't have them.
- UniXNU's stray `--help` and `--help.json` stay out. Commit only when the owner asks, and stage by explicit path.

## Light sensor (2026-12-13, research only)

- The S9+'s ambient light sensor is an ams TMD4906 (also proximity, CCT and flicker). Lineage reaches it only through the
  Snapdragon sensor co-processor (SLPI: `ssc_core`, `subsys_slpi`, `pil_slpi_region`); the device tree has no AP-side I2C node for it.
- So XNU needs, as mainline does on SDM845 phones: SLPI firmware (`slpi.mdt` + segments, from the phone's firmware partition)
  started through TrustZone PAS (init-image, mem-setup, auth-and-reset, peripheral 12), its power rails (RPMh lcx/lmx), SMEM, GLINK
  over SMEM ("dsps" edge) with its IPC interrupt, QRTR, then the SEE client protocol (QMI service 400, protobuf) for the
  `ambient_light` sensor. On SDM845 the SLPI also reads its sensor registry and config files from the AP over FastRPC (what
  hexagonrpcd serves on postmarketOS).
- Reusable: chiba233's Trogdor-ipadOS (BSD-2-Clause) `coachz-prelink-wifi.patch` (~6100 lines) brings up SC7180's modem the same
  way: PAS/MBA, SMEM, SMP2P, GLINK, QRTR, rmtfs; UniXNU's QcomBaseband already speaks QMI over QRTR. That stack would also serve
  audio (ADSP) and cellular (MPSS), so it is shared ground rather than a light-sensor-only cost.

- Stage 1 (`package/Sdm845Slpi.cpp`, `s9slpi=1`, entry `xnu-ios27-slpi`, read only). slpi1 (2026-12-13): TrustZone offers every
  PAS call (init-image, mem-setup, auth-and-reset, shutdown, is-supported) and assign-mem, but PAS IS_SUPPORTED(12) answered 0.
  SMEM is set up (version 12, 13 partitions); APPS<->DSPS (hosts 0/3) is at 0x15f000, 0x30000 bytes, with no items yet (GLINK's
  descriptor and FIFOs are the AP's to allocate, as mainline does). AOP's QMP mailbox: 'MAIL', version 1, message area 104 bytes
  at 0xc0. In Lineage the sensor LDO GPIO (TLMM 8) is an output held low while the sensors work. Firmware: `slpi.mdt` +
  `slpi.b00`-`b22` (~6.4 MB) on apnhlos (FAT); the TMD4906 config `/vendor/etc/sensors/config/sdm845_tmd4906_0.json`, the
  registry under `/persist/sensors/registry` (both ext4).
- slpi2: IS_SUPPORTED answered 0 for every id (1, 4, 6, 9, 12, 13, 18; 4 and 6 with status 0xffcfffc0), and the GPU's zap shader
  (id 13) loads through PAS every boot (`Sdm845GpuProbe.cpp` zapLoad), so the answer means nothing here.
- Stage 2 (`s9slpi=2`): a kernel thread opens `/dev/disk0s16` (apnhlos), reads FAT16/32 itself (iOS has no FAT in the kernel),
  puts `image/slpi.mdt` (exactly the PAS metadata) at 0x8c40c000, tells AOP `load_state slpi on` over QMP (kick: APCS IPC
  0x1799000c bit 0), then PAS init-image(12), mem-setup(12, 0x96700000, 16 MiB), each `slpi.bNN` to its place, auth-and-reset(12),
  and watches the APPS<->DSPS SMEM partition for 20 s. The firmware is relocatable and spans exactly UEFI's 16 MiB "SLPI" reserve.
  A copy of it is in `out/firmware/slpi/` (git-ignored) for reading on the Mac.
- slpi3 (2026-12-13): **the SLPI runs.** /dev/disk0s16 opened 2 s in; FAT16 (4096-byte sectors, 16 KiB clusters); QMP opened and
  load_state accepted; init-image, mem-setup, the 22 segments and auth-and-reset all 0. Within 250 ms the SLPI allocated, in the
  APPS<->DSPS partition: SMP2P item 481 ('$SMP', version 1, 0x158 bytes), item 608, GLINK's descriptor 478 (32 bytes) and FIFO 480
  (16 KiB, its transmit side). The boot ran its full 1500 s with SpringBoard and backboardd stable and 57 apps.
- Next (stage 3): GLINK over SMEM as mainline's qcom_glink_smem (the AP allocates FIFO 479, 16 KiB; descriptor words: tx tail/head,
  rx tail/head; our kick is bit 24 of 0x1799000c; SPI 170 or polling for the SLPI's), the GLINK handshake and the IPCRTR channel,
  then QRTR and QMI to the sensor client service (400). Coachz's `wg_*` functions are the model.
- slpi4 (`s9slpi=3`, stage 3): GLINK up (version 1, intent reuse), the SLPI opened `fastrpcglink-apps-dsp`, `glink_ssr`,
  `LOOPBACK_CTL_DSPS` and `IPCRTR`; IPCRTR open, QRTR hello from node 9, which announced 9 services (66, 4100, 43, 15 x2, 400 SEE,
  51 x2, 24). The SEE SUID lookup for `ambient_light` was accepted (QMI result 0) but no event came: no sensor registers until the
  SLPI has its registry, which it reads from the AP over FastRPC (as postmarketOS's hexagonrpcd serves it).
- Stage 4 (`s9slpi=4`): FastRPC as Linux's `drivers/misc/fastrpc.c` puts it on the wire, then hexagonrpcd's listener loop
  (`adsp_listener` init2/next2 on handle 3; remotectl open for `apps_std`; apps_std fopen_with_env, fread, fseek, fclose, opendir,
  readdir, closedir, stat) serving the phone's own `/mnt/vendor/persist/sensors` and `/vendor/etc/sensors`, copied into
  `out/firmware/sensors` and `out/firmware/vendor-sensors` (git-ignored) and packed into the kernel at build time (123 files,
  100 KB).
- Where the FastRPC buffer can live (slpi5-slpi13): the SLPI and TrustZone take 32-bit addresses, and XNU owns no RAM below 4 GiB
  (its window starts at 0x1_0000_0000), so every contiguous allocation lands above it (slpi5, slpi6, slpi11: 64 runs tried).
  UEFI's MBA reserve reset the phone (slpi7). The "IPA and GPU" reserve past the zap metadata stalls the first write once PAS has
  run (slpi8-slpi10: bzero, then even aligned word stores). What works: S9Log's UFS_DMA reserve (0xAA100000, 1 MiB,
  EfiReservedMemoryType), past the 0x99000 the UFS driver uses: 124 KiB at **0xAA1A0000**, mapped cached, `dc civac` around each
  transfer. Without a hyp assign the SLPI's first access is an XPU fault that resets the phone ~2.5 min in (slpi12, slpi13).
- The hyp assign (slpi14-slpi16): FastRPC waits until 150 s of uptime (`s9slpi-rpcat=`) and sleeps 3 s after each risky step, so
  the line before a reset leaves over USB. HLOS -> {HLOS, SSC_Q6, ADSP_Q6} answers -2 (EINVAL_ARG); with MSS_MSA (mainline's
  sdm845 list) TrustZone never returns (the modem is not running; slpi15); **HLOS -> {HLOS, SSC_Q6} works** (slpi16). A page of
  XNU's own RAM gets -2 too (the control).
- slpi16 (2026-12-13): **FastRPC works.** Attach to the sensors PD, remotectl open, listener register, init2, all 0; the sensors PD
  then read its whole registry from us (1634 requests: `sns_reg_config`, `sns_reg_version`, the `registry/` files for ak0991x,
  lps22hb, lsm6dsm, tmd4906 and the sns_* algorithms; only `/sys/devices/soc0/*` and `ssc_hw_rev` missing) and tried to write
  back its parsed configs 1040 times (refused). The SUID lookup still answered result 0 with no event: the request had
  `susp_config` and `request` as fields 4 and 3 instead of 3 and 4. slpi17 swaps them and sinks the writes (fwrite accepted and
  dropped). The UI stayed up throughout (57 apps).
- slpi17 (2026-12-13): **the light sensor works.** The SUID lookup answered with the `ambient_light` SUID, the on-change request
  (514) was taken, and lux events came steadily: 28-29 lux in room light, 1-2 lux later in the dark (100+ samples in 25 min).
  The registry's 104 write opens (53 KB) were sunk with no failures. The lux is in sysctl `debug.s9lux`
  ({ lux x 1000, samples, uptime ns }, read only).
- Handing it to iOS (not yet tested on the phone): CoreBrightness takes an ALS from any HID event service whose DeviceUsagePairs hold
  { 0xff00, 4 } or { 0x20, 0x41 } (`+[CBALSNode matchingCriteria]`), reads "Built-In", "Placement", "Orientation",
  "SensorLocation", "ALSSensorType" and the integration times if present, and takes the lux from an AmbientLightSensor event's
  level (field 0xc0000) unless the service reports float lux. `package/s9tools/s9als.m` is a HIDVirtualEventService (HID.framework)
  with those properties that polls `debug.s9lux` and dispatches one event per new sample (`s9als -r` prints a reading). It is
  built in `out/als-24B156` (also in `build-devtools-ios.py` for fresh installs), admitted by trust bundle `22461c5e…` (the csfix
  bundle plus s9als, pinned in the 24B156 profile; build payloads with `--trust-cache ../unixnu-s9plus/out/als-24B156/owner-trust.bundle`).
- **Superseded 2026-12-23 ("Automatic brightness"): the kernel does this now.** The old next step: copy `out/als-24B156/root/bin/s9als` to `/private/var/s9dev/bin` (a #30 write: the owner said "Not now" on 2026-12-13),
  run it from the dev shell in an `xnu-ios27-slpi` boot, and check the unified log (s9log) for CoreBrightness's "ALS service ...
  ready". Then start it at boot (a second deny-exec swap, as s9devd's) and put `s9slpi=4` in the default entry.

## Everyday lag, Bluetooth mouse, corners, Apple Account (2026-12-22, uw22-uw33)

Measured with `experiments/multitask/`: `multitask.sh` (opens 8 apps, scrolls, 2 rounds), `hangs.sh` (counts iOS's own "Hang detected" lines from
the persistent log), `cpu.py`, `kprof.py`, `net.sh`. All freezes over the same ~110 s:

| Run | Change | Freezes | SpringBoard only |
|---|---|---|---|
| uw22 | before | 30, 12.9 s | |
| uw23 | `s9govfast`: clocks up within 100 ms and at a touch (`Sdm845Thermal.cpp`) | 22, 8.5 s | 15, 5.4 s |
| uw28 | snapshots cacheable, no development-kernel checks | 20, 8.5 s | 16, 5.4 s |
| uw32 | **cores signal each other** | 14, 5.8 s | 9, 2.7 s |
| uw33 | the same without `s9ipipoll` | 14, 9.4 s | 10, 6.9 s |

uw33's total has one 4.0 s stall, SpringBoard waiting for `cameracaptured` at the first unlock after boot (once a boot; 2.0 s in uw25). Without it: 13, 5.3 s.
One run each, so small differences mean nothing.

- **Cores never signalled each other until now.** `ArmCpu.cpp` sent its SGI with `"dsb ishst; msr icc_sgi1r_el1, %0; isb"`. In Apple's arm64 assembler `;` starts
  a comment, so only the `dsb` was assembled. The tests that "proved" SGIs don't arrive here (root54-62, s9gic, s9gic3) were cut the same way. **Use `\n\t` in
  inline assembly, never `;`**, and check with `llvm-objdump` that the instruction is there. All 42 places are fixed (ArmCpu, LegacyDisplayProbe, s9-timer-state). A busy
  core's signal waited 0.36 ms on average, up to 8.9 ms (uw25, 60,762 in a minute); each core now takes tens of thousands of SGIs in 3 minutes.
  `s9ipipoll=1000` is out of `xnu-ios27-user` (other entries still have it; harmless). Sleep, wake and Wi-Fi work without it (uw33). Everything written earlier
  about SGIs not arriving, here and in `docs/ios26-27.md`, is wrong for this reason.
- The old GIC self tests run only with `s9gictest=1`; their SGIs now arrive and panic ArmCpu (uw31). Before the fix one of them (`s9Gic3Watch`) could spin forever at 60 s.
- **App snapshots:** SpringBoard spent ~780 ms of CPU per app switch encoding a JPEG out of write-combined memory. A `board.toml` text fixup makes CoreAnimation's
  render-server snapshots cacheable (`dyld_shared_cache_arm64e.01,40258a0`). JPEG samples 12140 -> 1718. Making every CoreAnimation surface cacheable doubled the GPU submissions' cache
  upkeep (uw25), so only that one creator is changed.
- **`s9-release-checks.patch`:** assertions, lock checks and interrupt timing off by default, as in a release kernel; `validation_disables=0` brings them back.
- **Profiler:** `s9profk=1` samples where the kernel is (`kprof.py KLOG BUILD`); `s9prof=kernel_task` samples kernel threads. Entries `xnu-ios27-prof-sb`, `xnu-ios27-prof-kt`.
- **Bluetooth:** three more `bluetoothd` fixups. Switching it off called an empty function (crash at every start, Settings froze up to 17 s); the chip has no LE Extended
  Advertising, so every low-energy scan failed. uw23: no crash, scans hear advertisements. uw34: the owner's mouse connected, but the link hung in `LE_READY_WAIT_FOR_LENGTH` (the chip never reports a data length change), so pairing never started; uw35 skips that wait (fixup `3aa34c`) and has a trace (`s9bt: hci`, opcodes and status only, `s9bttrace=0` off). uw35: pairing ran up to the confirm value, which the mouse refused (reason 4): iOS never gave the chip its random address (0x2005), because the advertising-set set-up fails on this chip (error 105) and returns before that step. uw37: fixup `7d57e8` (one plain advertiser) and the address is set, status 0; `s9bt: pairing:` in the kernel log names which address iOS's value fits. **uw37, 2026-12-22: the owner's low-energy mouse (Rapoo) paired**, iOS's pairing value fits the address on air, `IOHIDUserDevice` + `AppleUserHIDEventDriver` came up and backboardd counted ~66 pointer events a second. No pointer was drawn because AssistiveTouch is off (an iPhone draws one only with it on; not tried yet). After 15 s the mouse went silent and the link ended 1.1 s later (0x08, supervision timeout 1 s); with AssistiveTouch on the owner sees the pointer move, and the mouse reconnects by itself without pairing again. Both drops came 1.0 s after its last movement: still, it answers only every ~0.68 s (its own latency 44 at 15 ms) and the HID profile's limit is 1 s. uw38: fixup `817bc8` makes that 3 s (applied when the page loads, at the first connection); the owner's check with the mouse left still is pending. In the same ~4 min of use Settings froze 8 times, 7.3 s in all, longest 2.4 s: not looked into yet. The phone's own LE advertising still fails.
- **Corners:** 1440 x 2760 in panel rows 100-2859 is the default (`native_ufs_dpu_letterbox_default`); `dpu-letterbox-w=1440 dpu-letterbox-h=2960` fills the panel. Checked in a
  screenshot, not by eye.
- **Wi-Fi (`net.sh`, 10 MB downloads):** 6 of 6 at 17-20 Mbit/s with polling, 6 of 6 at 21-24 without, 3 of 3 at 14-15 right after a screen sleep of ~100 s.
- **Apple Account:** sign-in can't work now. Apple's server answers, but the phone's provisioning fails at its last step (`ADIProvisioningEnd` -43004) and there is no genuine
  device identity, which push, iMessage and FaceTime need. That isn't something to forge.
- **5.25 GiB for iOS (uw34, on by default):** `board.toml` `owned_memory_size = "0x150000000"` with `owned_memory_excluded_ranges = 256`, and UniXNU's
  `window-memory-excluded-ranges.patch` (upstream had not run it on hardware). `hw.memsize` 5358 MiB. App memory compressed after the test: 0.3 GB, was 1.4 GB.
  uw34: 11 freezes, 5.0 s. Wi-Fi 4 of 4 and, after a screen sleep, 3 of 3 downloads; Safari, Settings, App Store and Photos open. One boot of ~8 minutes so far.
- **Slow memory while the CPU works (2026-12-22, uw38-uw45).** Opening a Settings page froze 0.4-2 s. The profile (uw42, entry
  `xnu-ios27-prof-pref`) has the main thread on the CPU for about 1 s a page, ~90 % of it in user space, spread over the Swift runtime, UIKit,
  SwiftUI and AttributeGraph with no single hot spot. The memory under it was slow: the L3 stayed at UEFI's 940 of 1478 MHz, and DDR followed only
  the GPU's vote, so with the GPU quiet it sat at its lowest level.
  - **Speed test** (`s9memtest=1`, entry `xnu-ios27-memtest`): a random read in 24 MB takes 390 ns at bus level 1 and 175-180 ns at level 5; a copy
    runs 2.5-3.4 against 6.7-7.3 GB/s; a read in 1 MB takes 20-22 ns with the L3 at 940 MHz and 16-19 ns at 1478.
  - **Fix:** with the big cluster at 1500 MHz or more, the L3 goes to its top (`Sdm845Thermal.cpp`, `s9l3gov=0`: off) and the GPU's governor votes at
    least bus level 5 (`s9cpubus=`, 0: off). Both drop back when the CPUs idle.
  - **Result, within one boot (uw44, `settings.sh`, three alternating rounds each):** 15.9-17.2 s of freezes without, 9.8-10.0 s with. Holding both
    clusters at their top clocks as well adds nothing (9.7-9.9 s).
  - **Compare within a boot only** (`experiments/multitask/ab.sh`, `debug.s9mem`). The first round after a boot is far slower (uw43: 18.3 s, then
    ~10 s), so the runs from separate boots, the earlier app-switch numbers above included, say little about small differences. uw41 is no evidence
    either: `xnu-ios27-cpumax` was already an older entry with other options.
  - **App switching (uw45, `multitask.sh`, on/off alternating, on first):** on 4.9, 2.2, 1.9 s; off 3.3, 2.9, 4.7 s. Probably a small gain once
    warm, but the rounds overlap. What's left there is mostly SpringBoard, 0.25-0.4 s at a time.
  - **Thermal caps:** until uw45 any cap, even one step, dropped the L3 and DDR; now only one that takes the big cluster below 1500 MHz does. The
    first Settings round after the boot was no better for it (uw45: 22.9 s, uw43: 18.3 s, one run each); see the next point. Peak 77.5 C in both
    uw44 and uw45, no panic.
  - **The slow first round is iOS's own start-up work.** `s9cputop` in uw43, uw44 and uw45: all eight cores are full (about 790 of 800 %) from 30 to
    90 s, 430-610 % from 90 to 150 s, then 90-150 % with the same Settings test running. It is many processes at once (SpringBoard, iconservicesagent,
    chronod and widgets, amsengagementd, News, sharingd, healthd, mediaanalysisd, duetexpertd), and the first round began in the middle of it. Start
    comparisons at 150 s or later.
- **The app in front lost the big cores to background work (2026-12-23, uw46).** With all cores busy, the kernel put a thread on an idle small core, or on
  whichever core ran the least important thread, big or small. `s9core:` lines (with `s9cputop=`; ms on big/small cores, on small ones while a big core ran
  less important work, waiting, longest wait) showed the open app's main threads on small cores 60 % of the time.
  - `s9-ui-big-first.patch`: a thread at base priority 46-79 takes the big core running the least important thread, if that is at 37 or below, and leaves a
    small core for one at its next check. On by default; `debug.s9uibig=0` turns it off in a running system. On small cores now: 17 %.
  - **Freezes in Settings beside eight busy loops, within one boot (`LOAD=8 ROUNDS=1`, on first, alternating):** on 9.4, 8.9, 10.9, 11.0 s; off 14.9, 15.9,
    18.7 s. During the start-up work itself one round each way says little: on 8.0 s, off 9.6 s. Peak 79.5 C, no panic.
- **Still open for speed:** the ~1 s of app work a Settings page takes, App Store opening (0.7-0.9 s); page faults of
  16 MiB pictures in 4 KiB pages.

## Sleep, first step (2026-12-14)

**2026-12-22: the cause below was wrong.** The SGIs were never sent; see "Everyday lag" above. The everyday entry no longer polls.

- The cause of the drain with the screen off: cross-core SGIs don't arrive on this phone (docs/ios26-27.md, root54-62), so
  `s9-ipi-poll.patch` wakes every idle core every `s9ipipoll=` µs (1000 in every entry) to look for signals, screen on or off.
- `s9ipipoll-dark=<µs>` (`Sdm845Backlight.cpp`, `screenDark`): iOS's display-off reaches the kernel as a brightness request of 0,
  and wake as one above 0. Between the two, idle cores poll at that interval instead. Each change logs `s9sleep:` with the idle
  pops capped per second over the period that just ended. Off unless set; entry `xnu-ios27-sleep` is `xnu-ios27-user` plus
  `s9ipipoll-dark=20000`.
- sleep1 (`experiments/user/run.sh`, LONG=1800): 15 `s9sleep:` lines. Lit, at the 1 ms poll, 2,700-5,600 idle pops a second;
  dark, at 20 ms, 5-86 a second (the dark stretches lasted only 1-23 s, since the run opens an app every 5 minutes). Every wake
  came back, SpringBoard and backboardd never restarted, 57 apps, no panic, no stackshot timeout.
- sleep2 (STEP=1200): two 15-minute dark stretches at 237-247 idle pops a second against 3,300-5,000 lit (about 95% fewer);
  every wake came back, no panic. During the second dark stretch the owner saw the panel **white and green and blurry**, while
  the framebuffer read black (`fb-shot.sh`: 0.0% lit) and the panel's brightness read 0: display-off only faded the
  brightness to 0, and the panel itself stayed on. Stopped at the owner's word (`dev-ssh.sh --end`).
- `s9dispoff=1` (`Sdm845Backlight.cpp`, `panelPower`): DCS SET_DISPLAY_OFF (0x28) at the end of a fade to 0, SET_DISPLAY_ON (0x29)
  before the next level above 0. In `xnu-ios27-sleep`.
- sleep3 (`s9dispoff=1`, STEP=900): 5 display offs and 4 ons sent, none failed; 10-minute dark stretches at 237-244 idle pops a
  second against 3,100-6,400 lit; each wake's screenshot is a full UI (99.9% lit); SpringBoard 33 and backboardd 68 throughout,
  no panic, 2,924 s up. **Seen by eye in bt2 (2026-12-14): the panel went black** at display-off. Both are now in
  `xnu-ios27-user`.
- Not measured: the battery current. The fuel gauge reads it (`s9batt:` lines, mA), but with USB in the battery charges, so a
  drain figure needs a run on battery alone. Real suspend (cores powered down through PSCI CPU_SUSPEND, RPMh sleep) is not started.

- **Measured since (night of 2026-12-22, uw45, the Mac off):** 300-350 mA with the screen off and the CPU at about 7 %, so roughly 10 % an hour, 10 h of
  standby. 100 % to 12.3 % by the time the Mac was back.

### Charging (2026-12-23, `Sdm845Battery.cpp`)

- **Until now iOS did not charge the phone.** Samsung's driver arms the MAX77705 charger's watchdog and nobody reset it under iOS, so the charger turned itself
  off about 55 s after our driver started (`dtls` x/3b/x, 0 mA) in every run below 97 % since 2026-12-11, and stayed off after replugging too. Lineage hid it
  by charging between runs. The battery temperature was wrong as well: that register only holds what the host last wrote (37.0 C a whole night).
- **Now:** the battery's, charger's and port's thermistors come from the PM8998's ADC (channels 0x54, 0x50, 0x56, the DT's tables; Lineage's raw code 5304 gives
  its 41.1 C), and the watchdog is reset only after a good battery temperature, so charging stops by itself if the sensor, the bus or the thread fails.
  Samsung's limits apply: 1250 mA and 4.15 V from 41 C, 800 mA below 15 C, stop at 50 and 0 C, 10 h without getting full; ours: port at 60 / 70 C.
- **9 V:** the MAX77705's USB-C controller (0x25) runs the protocols on one command each: USB PD (0x30 lists the supplies, 0x32 picks one), Samsung's AFC (0x21,
  byte 0x46), QC 2.0 (0x22, 0x09). 1650 mA in, 2500 mA to the battery, as in the DT. Asked for only from a wall charger or a PD source; a charger that drops
  out twice after being asked isn't asked again until one has stayed in for a minute.
- **Seen:** on the Mac's port (5 V, Type-C 3 A) 1.2 A while iOS starts, then 1.87 A, 39.6 to 48.0 % in ten minutes (uw47); Lineage took 1.24-1.4 A there, though
  on a warmer battery. The 41 C limit went on and off as it should. **Not tested: 9 V, as there is no fast charger here** (the owner, 2026-12-23), nor the cold and hot
  stops. Full works: 100 %, 0 mA, 30 C (uw48).
- `s9chg:` lines give all of it; `s9chg=` or `debug.s9chg`: 0 reads only, 1 stays at 5 V, 2 (default) asks for 9 V.

### Screen rotation (2026-12-23, uw60-uw68): works, in the everyday entry

- **State:** the accelerometer, gyroscope and compass stream from the sensor co-processor into iOS, and apps that turn on an iPhone turn here
  (Calculator, Calendar, Notes, Reminders, Safari, Maps checked). Calendar scrolls at 53-58 frames/s in landscape. Standby is unchanged (139-150 mA
  median: the streams stop in the dark). Tested with made-up tilts (`debug.s9tilt`), **not yet by turning the phone by hand.** Settings and the home
  screen stay upright: Apple's own app file allows Settings on iPhone portrait only.
- **Kernel:** `package/Sdm845Slpi.cpp` (`s9slpi=4`, mask `s9sens=`) reads accelerometer, gyroscope, compass, pressure and proximity and works out the
  position from gravity (Samsung's firmware has no orientation sensor). `package/HidInputProbe.cpp` and UniXNU's `drivers/ShengHidInput` publish four HID
  devices before backboardd starts, which looks for them once. `debug.s9sens` shows the readings.
- **What iOS needed, one boot each:**
  - Usage pairs of an iPhone 11's motion chip: {0xff00,3}, {0xff00,9}, {0xff00,0xa}, and orientation {0x20,0x8a}. CoreMotion picks by the 20-byte
    `/product/product-id` (board.toml `[adt.product.bytes]`: the model's id from Apple's own N104AP device tree, not a unit's).
  - A clock with every event, or each is "stale (@ 0)": a child vendor event {0xff15,2}, which IOHIDEventDriver makes from a {0xff00,0x23} collection.
  - **Never {0xff0c,3}:** that is the raise-to-wake detector's pair, and SpringBoard aborted on the first sample (uw63).
- **Drawing landscape:** first nothing turned on screen. CoreAnimation asks for a 2760x1440 framebuffer turned by the GPU over the portrait surface, and the
  bridge's library refused it (rows shorter than the texture's). Bridge patch `0044-framebuffer-turned-over-the-stored-rows.patch` (gpu bundle **0069**, on #30
  since uw66) allows it, but turning costs four 16 MB copies per interrupted pass: 4 frames/s. The fix is a text fixup in board.toml (QuartzCore,
  `tbnz` -> `nop` at 0x18434f310): the path Apple's devices with framebuffer compression take, which draws landscape straight into the portrait
  surface. 0044 stays as the net for other clients.
- **Side effect of the model id:** locationd took the iPhone 11's Intel GPS receiver and waited for ever for that modem, so its own heartbeat ended it every
  240 s, and Maps and its permission prompt were killed. Text fixup in board.toml: `CLGnssUnknownDevice`, as before the id.
- **Tools:** `experiments/stacks/` (all threads of a phone process; found the locationd wait). The bridge now logs a process's first four refused surfaces
  ("NativeAdrenoMetal surface refused at step"); its full table is in the system log with `diag=1` (entry `xnu-ios27-sensdiag`).
- **gpu bundle 0069** needs `--trust-cache out/gpu-24B156-0069/owner-trust.bundle` (`cf0795ee...`, pinned) and
  `CODE_RANGES=out/gpu-24B156-0069/S9CodeRanges-24B156-gpu-0069.bin`. Rollback: `G=out/gpu-24B156-0068/root experiments/gpu0041/put.sh`.
- **Left:** pressure to iOS; proximity on purpose not until calls work (backboardd takes a discrete sensor with `Placement` 1 and events of type 14, constructor
  0xfffffff0099fa5d4; only calls and a few apps use it, and a wrong "near" blocks touch); compass calibration (raw values carry the phone's own field), and see the next section for the light sensor.

### Automatic brightness (2026-12-23, uw69): works, in the everyday entry

- **Result:** settled panel level (of 1023) at 2-3 lux 21, 5 lux 36, 100 lux 189, 1,000 lux 472, 10,000 lux 975, with iOS's own slow fades. The dark value is the
  sensor's own reading of the room; the others are made up with `debug.s9light=<lux>` (0 goes back to the sensor). Standby 136 mA median, unchanged;
  one locationd start and 0 panics in the run. **Not yet checked by eye.**
- **How:** no program on #30 (`s9als` isn't needed any more). `native_hid_sensor_allocate(4)` is a fifth HID device with the pair {0xff00,4}. IOHIDEventDriver
  has no light events, so each reading becomes `IOHIDEvent::ambientLightSensorEvent` (0xfffffff0099fa3c0 in 24B156, bound by
  `build-gop-legacy-display-fileset.py`; found as the constructor that stamps type 12) and goes through the driver's dispatchEvent (slot 198).
  `Sdm845Slpi.cpp` `lightReport` sends one with every change and one a second while the screen is lit, none in the dark.
- **Off switch:** Settings, Accessibility, Display & Text Size, Auto-Brightness.

### Phantom button presses (2026-12-23, uw72): fixed

- **What happened:** the screen lit itself, the phone locked, or an app closed, with nobody touching it, on most boots (uw48: 32 Power presses and 36 "cable out"
  in four hours). `package/Sdm845Buttons.cpp` took one PMIC read each 30 ms as the truth; the SPMI arbiter sometimes drops an observer's read
  (STATUS 8 or 9) or returns "done" with a wrong byte. A wrong Bixby bit is a Home press, a wrong PON byte is Power or the cable pulled.
- **Fix:** a dropped read is tried up to four times, and a change counts once three reads 4 ms apart agree. "s9buttons: ignored a reading that didn't last" lines
  count what it caught. Older measurements of wakes, drain and app freezes may hold some of these presses.

- **App-switch test after the fix** (`experiments/multitask`, uw72, 19:44): 8 freezes, 3.1 s in all, longest 0.63 s (uw34: 11 and 5.0 s). One run on one boot.
- **Going back and forth between the App Store and Settings** (`experiments/multitask/appstore.sh`, uw77 and pp1, 2026-12-23): 7 freezes, 4.0 s in 50 s;
  Settings froze 0.64-0.67 s on returns although it was running. The even ~530 ms per scene change (background, inactive, active) looked
  like a timeout; it isn't. Sampled (`xnu-ios27-prof-pref`), 92 % of the samples are its main thread computing: SwiftUI passing the new environment through its
  whole view graph (AttributeGraph `propagate_dirty`, `UpdateStack::update`) and laying it out again, 1.5-2.3 s of CPU per round trip, on a big
  core that reads 2803 MHz. No lock, disk or driver wait showed up. Nothing here for the kernel to win but raw speed; not measured: how the A75
  does on this code against Android on the same phone.

### Raise to wake (2026-12-23, uw70-uw72): iOS's side works, the real lift not yet tried

- **iOS:** a sixth HID device with the pair {0xff0c,3} (`native_hid_sensor_allocate(5)`) sends CoreMotion's gesture message: vendor event, 26 bytes, type 6,
  then notification (1 detected, 2 dismissed, 3 rejected, 4 about to), start pose, view pose, mode, host awake, inferred, ... (`wakeGesture` in
  `Sdm845Slpi.cpp`; names from `+[CMWakeGestureManager stringFor...]`). `debug.s9lift=1` sends one: SpringBoard logs "Detected", "sleep -> wake", source 20
  (lift to wake), and the lock screen shows. It goes dark after 2 s with nothing new on it, Apple's own limit (`LiftToWakeNoContent`).
- **The phone:** Samsung's `pickup` (event 1025) and `wake_up_motion` (event 774) run on the co-processor only while the screen is dark, so standby stays the
  same (146 mA median). A lift is not passed on while the proximity sensor is covered, within 0.5 s of the screen going dark, or within 2 s of
  the last. "s9slpi: pickup: event" and "wake_up_motion: event" lines show what they send. **Needs a person to lift the phone.**
- **Crash fixed on the way:** SpringBoard died once at a start (uw70) as CoreMotion configured the orientation device before opening it; text fixup in board.toml
  (`dyld_shared_cache_arm64e.11`, 0x1a8932a1c -> nop).

### Screen-off drain, halved (2026-12-23, `package/S9Dark.h`, `s9-dark.patch`)

- **Result:** 320 mA median with the screen dark before, 135-150 mA now (runs uw49-uw57), so about 5 % an hour instead of 10. Measured with the
  cable in and the phone on its battery (`debug.s9chg=3`), 5-15 minutes after a boot; **a whole night unplugged has not been measured.** iOS believes it has
  external power there and does more background work (mediaanalysisd, dasd) than it would unplugged.
- **What drew it, by switching each thing within one boot (medians):**
  - **UFS never slept: 261 -> 137 mA**, repeated (260 / 151). `s9ufsah8=<ms>` (default 10, 0 off) sets the host's auto-hibern8 (AHIT, CAP bit 23), lit as
    well: 508 -> 425 mA. No cost in the Settings test (uw56, after the warm-up: 5.31, 5.18, 5.24 s of freezes with, 5.19, 5.26, 4.86 without).
  - **Wi-Fi was awake while associated** (WLC_SET_PM 0): 172 against 129-137 mA with PM_FAST, which now applies in the dark. PM_MAX adds nothing.
    10 MB downloads in the dark still take 4-5 s.
  - **Threads, timers and clocks: 320 -> 250 mA** together: in the dark every thread takes a small core first, the L3 goes to 300 MHz, the touch,
    Bluetooth, Wi-Fi and governor loops look less often. A button press ends all of it at once, for ten seconds.
  - Five services (aonsensed, seputil, watchdogd, fskitd, spaceattributiond) exited without taking their messages and launchd started them again every 10 s:
    18,000 process starts in four hours. `deny-exec=@` covers them now, so the stand-in keeps their Mach services.
- **iPhone Storage** in Settings shows "Zero KB of Zero KB used" and no list. Not from the stand-in: the same with the real service (uw58, 2026-12-23).
  spaceattributiond logs "Volume (/private/var) doesn't support clone mapping" (and /private/var/mobile) and quits. That is a feature of the APFS volume, chosen
  when it is made: `newfs_apfs -x -c` sets it (VOL_CAP_FMT 0x04000000, checked on a Mac disk image), `diskutil addVolume` doesn't. `CLONE_MAP=1` makes
  `install/make-p30.sh` use it for Data and User; **not tried on the phone**, as it needs #30 written afresh. If it works there, take spaceattributiond off
  `s9-dark.patch`'s list.
- **What made no difference (don't try again):** the big cores never started (`cpus=4`: 282 mA against ~255, so core power-down isn't worth building), the
  DSI clocks off and MDP at 19.2 MHz, both USB PHYs off (~125 mA quiet either way, few readings), the firmware's DDR/LLCC/NOC votes lowered (MC0 is
  held at ~1340 MHz).
- **Left:** GPU shader cores off (SPTPRAC, GMU 0x506a204 = 0x778001) about 10 mA, but by hand the phone hung the second time; it needs the GMU's own idle
  states. Turning off MDP's core clock (DISPCC 0x200c) hangs the phone: the status line reads its registers.
- **Tools:** `debug.s9dark` (mask, 0 off, 15 default; `s9dark=`), `debug.s9lab` (register, RPMh and PMIC access, only in `xnu-ios27-lab`), and
  `experiments/power/lab.sh`. `xnu-ios27-lab4` has the four small cores only.

### Deeper sleep: what it would take (2026-12-22, read only, nothing built; uw52 showed core power-down saves nothing here)

- **Lineage's states:** WFI, `pc` (PSCI mode 3) and `rail-pc` (mode 4), plus one cluster state (0xc24). There's no retention state: both deeper ones
  lose the core's registers. In a few minutes of mostly idle Lineage, cpu4 spent 53 s in `rail-pc` against 15 s in WFI; `pc` was never used.
- **Smaller step: switch cores off while the panel is dark, start them again at wake.** XNU has the scheduler side (`sched_processor_exit_user`,
  `sched_processor_start_user`), but refuses here: `enable_processor_exit` is off and `ml_cpu_can_exit` returns false without USE_APPLEARMSMP
  (`osfmk/arm/cpu_common.c`). Missing on our side: `ArmCpu::quiesceCPU`/`haltCPU` (GIC redistributor and timer off, then PSCI CPU_OFF), `startCPU`
  for a core that ran before, and a check of the resume path (`arm_init_cpu`). `s9-cpu-start-clean.patch`'s cache lesson applies again.
- **Full step:** PSCI CPU_SUSPEND from idle with the context saved and an identity-mapped resume, then the cluster state and RPMh sleep votes.
- **Measure first.** Switching cores off may save little if DDR, UFS and the clocks held at their top steps cost more. `s9batt:` logs the current in mA
  every 10 s, but only an unplugged run shows drain: screen off, cable out for 15 minutes, then plugged in again and the ring read (64 KiB).

## Bluetooth: the path (2026-12-14, research only, nothing built)

- **iOS 27.2.1 still has the UART path the S9+ needs.**
  - `bluetoothd` opens `/dev/uart.bluetooth` or `/dev/cu.bluetooth`. Without either it logs "No valid serial port found (tried
    cu.bluetooth and uart.bluetooth)".
  - `BlueTool` has an H4 UART transport (`-d <device>`, `btuart`, baud setting, `-w` to download a `.hcd` patch file).
  - BlueTool runs `/etc/bluetool/<name>.boot.script` and uses `/dev/btreset`, `/dev/btwake` and `/dev/btpoweroff`.
  - It knows Broadcom BCM4345/4350/4357 boards by name. `/etc/bluetool/` is absent from 24B156's OS image (n104 is PCIe).
- **The hardware, from the mainline work (README "Bluetooth", `linux-s9plus` patch 0007):**
  - The BCM4361 speaks HCI over QUP SE6's 4-wire UART (`0x898000`, GPIO 45-48).
  - BT_REG_ON is PM8998 GPIO 3, BT_WAKE is GPIO 136 and HOST_WAKE is GPIO 108.
  - The chip answers at 115200 with flow control and takes Samsung's patch file, "BCM4361B2 Star 1QW". It must be power-cycled
    after boot: Linux's own boot start fails, and `s9-bt-rebind` fixes that.
  - Its firmware rejects LE Read Transmit Power (0x204b).
- **To build, in order:**
  1. A GENI UART driver for SE6: FIFO mode, 115200 then 3 Mbaud, RTS/CTS.
  2. Publish it through IOSerialFamily as an IOSerialStreamSync with IOTTYBaseName `uart` and IOTTYSuffix `bluetooth`. The
     24B156 kernelcache has `com.apple.iokit.IOSerialFamily`; add it to the profile's prelink `roots`.
  3. BT_REG_ON through the PMIC's SPMI GPIO, cycled low then high after the UART is up (the lesson from Linux).
  4. The `.hcd` from Lineage's vendor partition, which `pull-firmware.sh` can copy.
  5. A boot script or a BlueTool run under `/private/var/s9dev`.
  6. Then see what bluetoothd asks of the device tree (`bluetooth` node properties, `IODeviceTree:/centauri` is the newer
     chips') before Settings lists the controller.
- **Done so far** (`package/Sdm845Bluetooth.cpp`, `s9bt=`, called from `native_legacy_display_late_probe`; in `xnu-ios27-sleep`):
  - bt1 (`s9bt=1`, read only): UEFI leaves it all off. Wrapper 0 isn't voted (GCC 0x5200c read 0x10800000), SE6's branch is
    off, pins 45-48 are plain pulled-down GPIOs (function 0), and PM8998 GPIO 3 is an input (mode 0, en 0x80), so nothing
    drives BT_REG_ON.
  - bt2 (`s9bt=2`): voting wrapper 0's M/S AHB and SE6 (bits 6, 7, 16, as the touch probe does for wrapper 1) gets SE6's branch
    running in 100 us. **SE6 holds UART firmware** (FW_REVISION 0x201, protocol 2), HW_PARAM_0 0x20202864, the engine idle.
    No panic in either.
- bt3 (`s9bt=3`): **the UART works in loopback.** SE6's RCG isn't in DFS mode (DFSR 0x8020), so it's set directly to 7.3728 MHz
  (CFG 0x2601, M 0x180, N 0xc476, D 0xc2f6). QUP HW_VER is 0x10010000, so oversampling is 32 and the divider 2 gives 115200
  exactly. 6 of 6 bytes came back.
- bt4 (`s9bt=4`): **the chip answers.**
  - BT_REG_ON's writable SPMI channel is APID 167 (owner EE 0); its three writes succeeded (mode 1, out_src 0x80).
  - Pins 45-48 were muxed to qup6 (cfg 0x5 0x4 0x4 0x7) and BT_WAKE driven high. After 150 ms, HCI_Reset got
    `04 0e 04 01 03 0c 00`.
  - Read Local Version: HCI 9 (Bluetooth 5.0), LMP 9, manufacturer 0x0f (Broadcom), LMP subversion 0x4309.
  - Everything was put back afterwards, and nothing panicked.
- bt5 (`s9bt=5`, on its own thread): **the patch file loads.**
  - The file is `out/firmware/bcm4361B2_murata.hcd`, pulled by `install/pull-firmware.sh` and packed into the kernel as `s9_bt_hcd`.
  - Download Minidriver, then 396 records (96,883 bytes) in 9.0 s at 115200, then HCI_Reset completes.
  - The patched firmware reports revision 0xdc and its name, "BCM4361B2 Star 1QW ANT1 [Version: 0108.0220]", the same as
    under Linux.
  - The chip came up at the first power-on, about 25 s into boot. Linux's boot-time failure didn't happen here.
- **The iOS side: what 24B156's bluetoothd wants** (disassembled with llvm-objdump on 2026-12-14; addresses are bluetoothd's):
  - **Bluetooth present?** At start (0x1001f4ee0) it needs a local MAC address, read from the boot-args or the DT.
    "FindLocalMacAddress did not find bootargs" covers the first; the second is the node's `local-mac-address`. Then one of
    `/dev/cu.bluetooth`, `/dev/uart.bluetooth`, or an IOService named `marconi-bt` or `bluetooth`. Otherwise Bluetooth is off.
  - **The transport type** (0x10030d404) is IODeviceTree `marconi-bt` or `bluetooth`'s `transport-encoding` (4 bytes),
    or the boot-arg `bt-transport-override=N` (N below 13), or the env `BT_HCI_TRANSPORT` (names). The jump table at
    0x100373e48 gives: 0 USB, **1 H4**, 2 H4DS, 3 H4BC, 4 H5, 5 BCSP (taken as USB), 6 APPLEBT, 7 PCIe Skywalk,
    9 Apple PCIe. **We want 1 (H4).**
  - **The speed** (0x10030d088) is the node's `transport-speed` (4 bytes, used if it's 0xe1 or more), or the env
    `BT_BAUDRATE`. The default seen is 0x249f00 (2,400,000).
  - **H4's device** ("POSIX" ops at 0x100c2ced8, open at 0x100273cec) is **not a tty**. bluetoothd:
    - opens `/dev/btwake`;
    - makes a kernel-control socket (PF_SYSTEM, SOCK_STREAM, SYSPROTO_CONTROL) and uses CTLIOCGINFO for
      **`com.apple.uart.sk.bluetooth`** (a different name can be passed in a comma list), then connects;
    - socket options at level 2: getsockopt 0x40487413 (TIOCGETA, a struct termios), cfmakeraw, cfsetspeed, setsockopt
      0x800c5414 (12 bytes) and setsockopt 0x80485414 ("IOAOSSKYSETCHANNELSPEC", the termios);
    - then **getsockopt 0x40105412 ("IOAOSSKYGETCHANNELUUID", 16 bytes)** and `os_channel_create(uuid)`, with kqueues
      on the channel's fd. There is no tty fallback.
    - The read side (0x100274a58) also handles a plain `read()`, but only when no channel was made.
  - **So the kernel needs:**
    1. A DT node `bluetooth` with `transport-encoding` = 1, `transport-speed` and `local-mac-address`.
    2. A kernel control `com.apple.uart.sk.bluetooth` (ctl_register) that answers those socket options.
    3. A Skywalk kernel-pipe nexus (`kern_nexus_controller_create` / `register_provider` / `alloc_provider_instance`
       and `kern_pbufpool_create`, all exported by our kernel). Its instance UUID is what IOAOSSKYGETCHANNELUUID returns.
       Its TX sync sends to SE6, and SE6's RX feeds its RX ring.
    4. `/dev/btwake` (a char device: BT_WAKE, TLMM 136).
    5. The kernel keeps the chip powered and patched, which bt5 already does.
  - BlueTool (`/etc/bluetool/*.boot.script`) may still be run by bluetoothd. If it is, a script on #30 is needed (ask first).
- **bt6 (`s9bt=6`, built): the transport, items 1-3 and 5 above.** `Sdm845Bluetooth.cpp` registers the kernel-pipe provider
  `com.apple.nexus.s9.bluetooth` (64 TX and RX slots, 1024-byte buffers), the control `com.apple.uart.sk.bluetooth`, and an
  IOService named `bluetooth` (on the platform expert) with transport-encoding 1, transport-speed 115200 and local-mac-address
  (boot-arg `s9btmac=<12 hex digits>`, else 02:53:39:42:54:01, locally administered; never logged). After the patch it gives the
  chip that address (Broadcom 0xfc01), keeps it powered, and polls SE6's RX FIFO into a 16 KiB ring on its own thread (1 ms after
  traffic, 10 ms when idle), waking the channel's RX ring. TX slots go out of SE6 as they come. `/dev/btwake` isn't built yet.
  - Result: all registered (nexus 0, control 0, service published), patch and address written, no panic. bluetoothd found the
    service ("DeviceTree transport = 0x00000001", "HCI Transport is set to H4", "bluetooth: Got local-mac-address") but never
    connected: "**Bluetooth is running inside a Virtual Machine, so skipping chip initialization**". Its test is
    `kern.hv_vmm_present`, which board.toml's `vmm-present = 1` sets (for AMFI).
  - Its log: `idevicesyslog` (libimobiledevice, over the pairing) streams the phone's unified log; filter it by
    `bluetoothd[<pid>]`. `kill -9` of bluetoothd makes launchd start a new one, so its startup can be read again. (Copying
    `/var/db/diagnostics` to the Mac and `log show --archive` printed nothing.)
- **bt7: board.toml's text fixup `bluetoothd,635c94,c0020034,16000014`** (cbz -> b at 0x100635c94, after the vtable call that asks
  whether it's a VM) so bluetoothd initialises the chip. The fixup applies to every boot of this payload, `s9bt` or not.
  - Result: "Booting chipset" runs BlueTool's built-in "boot" script over XPC (com.apple.BlueTool). BlueTool only knows Apple's
    boards (BCM4350, 4345C1, 4355C0/C1, 4357B1 ... by MobileGestalt product hash); here "Platform is (null)", "Manufacturer is
    -1", result 10 ("Couldn't find a platform / chipset / firmware combination"). bluetoothd (0x1004ddd84) maps result 0 to
    status 0, 10 or 13 to 2, others to 1; status 2 shut it down with exit(1) and launchd restarted it every ~10 s.
- **bt8: second fixup `bluetoothd,4dddf4,e803881a,08008052`** (the status is taken as 0; the kernel already did BlueTool's work).
  - Result: **iOS's Bluetooth stack runs on the BCM4361 over the kernel transport.** The kernel log shows the connect from
    bluetoothd, channel spec 1024/63/63, the instance bound, the uuid given and the channel open. bluetoothd: "HCI Transport is
    set to H4", "DeviceTree speed = 115200", the chip's supported-commands mask, extended and LE features, data length 251,
    "Stack initialization complete", STACK_READY / StackStarted, local name and address set, SDP records added, scans started.
  - What fails is Apple's own vendor commands (`BD_VSC_LE_META_ENA_FEATURES` status 701, scan filters 0xFCA0, multi-advertising
    status 105, "Could not start a LE scan STATUS 628"): Apple's Broadcom firmware has them, Samsung's doesn't.
  - Settings had no Bluetooth row (nor Wi-Fi): "Not including com.apple.settings.bluetooth due to being hidden", a MobileGestalt
    capability that's false. On a virtual platform that capability is `/chosen/mac-address-bluetooth0` (UniXNU
    `docs/porting/bluetooth.md`, as Wi-Fi's is `mac-address-wifi0`), and MobileGestalt caches it on the Data volume at first boot.
  - The termios set is 0x80487414 (`_IOW('t', 20, termios)`), not 0x80485414; fixed in bt9.
  - UniXNU's own Bluetooth path (QcaBluetooth, UniXNU-sheng's BluetoothProbe.cpp) replaces BlueTool and bluetoothd with patched
    signed copies; this board keeps Apple's and uses text fixups instead.
- **bt9:** the kernel sets `/chosen/mac-address-bluetooth0` (checked with ioreg; the termios set is now read: 115200, cflag
  0x38b00). The stack starts as in bt8. Settings still hides the row: this #30's MobileGestalt cache
  (`/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache/Library/Caches/com.apple.MobileGestalt.plist`,
  written Dec 13) was made before the property existed. Removing that one file (a #30 write: ask first) makes MobileGestalt
  rebuild it at the next boot; the same fresh cache is what the Settings glyph-icon fix needs.
- **bt10/bt11: `s9bt=6` is now in `xnu-ios27-user`.** bt10 booted that entry without it: with the fixups and no transport,
  bluetoothd aborted 13 times in ~3 min ("Bluetooth fatal error - crashing", reason 1201). bt11, with it: one bluetoothd for the
  whole check, the channel open, no exits, no panic.
- **mg1/mg2: the MobileGestalt cache (the owner approved removing it, 2026-12-14).** A root shell can't change anything in that
  group container (rm, touch and mv all EPERM, no sandbox denial logged), so the kernel does it: a run request
  `/private/var/s9dev/run/mgreset` holding "mgreset <this boot's token>" makes `Sdm845UfsProbe.cpp` (mgResetIfAsked, on the
  run-file thread) remove that one file through VNOP_REMOVE, once. mg2: "s9mgreset: MobileGestalt's cache removed (0)", then
  `dev-ssh.sh --reboot xnu-ios27-user`. The old file is kept in `out/mg-cache-backup/` (git-ignored).
  To repeat it: `./dev-ssh.sh 'T=$(/private/var/s9dev/bin/s9sysctl -n debug.s9boot); echo "mgreset $T" > /private/var/s9dev/run/mgreset'`,
  wait a few seconds for the "s9mgreset" log line, then reboot into iOS.
  - **Result: Settings has a Bluetooth row, Bluetooth is On, the phone is discoverable, and the scan lists a nearby device**
    (a DUALSHOCK 4 controller; `out/logs/m4-ios27-mg2-bt3.png`). Discovery runs end to end through the kernel transport.
  - The Settings glyph icons are still blank grey squares with the fresh cache, so that fix needs more than the cache.
- **icon1 (2026-12-14, approved: clear LaunchServices' icon cache on #30).** The kernel's run request takes a second word:
  "iconreset <token>" in `run/mgreset` renames `.../systemgroup.com.apple.lsd.iconscache/Library/Caches/com.apple.IconsCache`
  (59 `.isdata` files, 31 MB, from Nov 24) to `com.apple.IconsCache.s9old` with one VNOP_RENAME (kept, so it can be put back).
  Logged "moved aside (0)". After a reboot **about half the Settings icons draw** (Airplane Mode, General, Accessibility,
  Appearance, Display & Brightness, Search, Wallpaper, Notifications, Software Update, AirDrop, Screen Capture, AutoFill, Date &
  Time, Language & Region, VPN, the app icons); the rest stay blank 3 minutes later (`out/logs/m4-ios27-icon1-settings3.png`).
  The unified log says why: `iconservicesagent` renders new icons with CoreImage and gets "Software context does not yet support
  8bit working format" (36 times), with 14 persistent-store misses. Icons it already has draw; ones it must render fail.
  **Next:** why iconservicesagent's CoreImage gets a software context (no Metal device for that daemon, or the 8-bit format
  check), as the GPU sections above did for QuartzCore.
- **icon2 (2026-12-16, xnu-ios27-user, Settings opened over dev-ssh):** the same 44 "Software context does not yet support 8bit
  working format" lines from iconservicesagent (pid 257) in the run syslog, plus "Failed to identify recipe. Falling back to
  generic recipe", and no Metal-related line of its own. Its launch predates the syslog capture, so whether it loaded
  NativeAdrenoMetal (WidgetRenderer and mediaanalysisd do, later) isn't seen, and the plugin's per-client refusal text
  (`clientFailure`, streamed into the driver's report2) never shows in `s9gpu: metal ... report` (only backboardd's "P4 e0").
  Next: log the plugin's client open per process (a kernel line for each `clientDevice` result, with the process name), or
  restart iconservicesagent once the capture runs (`PRE=` in long.sh) and read its bundle load.
- **icon5/icon6 (2026-12-16): the cause, and fixed in the kernel.** icon5 force-restarted iconservicesagent under the capture: it
  loads NativeAdrenoMetal and opens the GPU (s9gpugrant), then "Autobox: iconservicesagent deny(1) syscall-mig 115", then Turnip's
  "BO map (VK_ERROR_MEMORY_MAP_FAILED)": its sandbox's kernel MIG filter refuses io_connect_map_memory_into_task (msgh_id 2863), so
  there is no Metal device and CoreImage goes to software (mediaanalysisd too). `s9-gpu-grant-map.patch` (device xnu-12377 series):
  ipc_kobject_server lets 2863 and 2864 (unmap) through when the connection's service grants the caller
  (IOUserClient.cpp `native_sandbox_grant_connect`, the same grant as the open). icon6: no denials, no map failures, no "8bit
  working format" lines; Settings' General page draws its header gear and most row icons (icon1 had grey squares for all).
  Still blank: AppleCare, AirPlay & Continuity, Picture in Picture, Dictionary, Legal; iconservicesagent logs 3 RenderBox
  "precondition failure" faults, the next thing to read.
- **icon7/icon8 (2026-12-16):** the main list: Airplane Mode, General, Accessibility, Appearance, Display & Brightness, Search,
  Wallpaper, Notifications, Game Center, iCloud and Apps draw; Bluetooth, Battery, Camera, Control Center, Home Screen, StandBy,
  Sounds, Focus, Screen Time, Passcode, Emergency SOS and Privacy & Security are blank (no grey square any more). The same set
  on every boot and after a forced restart, so not timing. icon8 (entry `xnu-ios27-loggpu`, log-gpu=1) shows: each RenderBox
  "precondition failure" follows the bridge refusing Apple's binary archives (RenderBox's archive.metallib, IconRendering's
  binary.metallib: `BinaryArchive(InvalidFile)`), and RenderBox then builds its pipelines itself, 7-9 s each (plane_color,
  primitive_image, primitive_color, custom_effect); "heap texture refused: OutOfMemory(Heap)" lines are the automatic heap's
  fallback (the texture is then made on its own), not a failure. Guess: the blank ones are the settings bundles' icons that
  iconservicesagent renders, the drawn ones Preferences' own.
- **icon10 (2026-12-16, read-only):** the icon cache (systemgroup.com.apple.lsd.iconscache/Library/Caches/com.apple.IconsCache, 231
  `.isdata`, nearly all written 2026-12-14 16:50-16:56; `.s9old` beside it is the icon1 reset) wasn't written while Settings opened.
  An `.isdata` is a 48-byte header (u32 9, u32 pixel bytes, u32 0, u32 scale, then point sizes as floats, then a format word: 0x20
  = BGRA8, 0x0102_40.. = RGBA half float) and the pixels. Twelve decoded (scratchpad script, decoded by hand) are all good icons
  (Appearance, Passwords, Hearing, Game Center, Weather, Stocks, News, Settings, Phone, TV Remote), so the cache isn't the
  problem. The blank rows are then the "dynamic icon" requests that skip the cache (9 a boot) and are drawn through RenderBox's
  pipelines (custom_effect and the rest, 7-9 s each to build): likely a metal2vulkan rendering fault in those. Next: a Mac-side run of
  RenderBox's custom_effect pipeline through the bridge, or log-gpu's pipeline journal for those functions.
  The 7-9 s builds were one-off: the first boot on which iconservicesagent had a GPU (icon8); icon9 took 0.6-2.4 s and icon10 logged
  one (the shader cache, /var/tmp/m2v, holds across boots). IconRendering.framework ships default.metallib (95,984 bytes) beside
  its refused binary.metallib, so its pipelines have source to build from.
- **icon11 (2026-12-17, built, in gpu bundle 0042):** boot-arg `metal-archive=empty` (plugin env NB_ARCHIVE_EMPTY): when the
  runtime can't read an existing binary archive file (Apple's own: RenderBox archive.metallib, IconRendering binary.metallib),
  newBinaryArchiveWithDescriptor: answers an empty archive instead of failing, as Metal loads another GPU's archive and only misses
  at lookup. Aim: RenderBox's "precondition failure" after each refusal (icon8). Test entry `xnu-ios27-archive` (user + that +
  log-gpu=1). **Result (icon11, 2026-12-17, iconservicesagent killed then Settings opened): the faults go, the icons don't
  come back.** The refused archives become empty ones, RenderBox then gets a plain `BinaryArchiveMiss` per pipeline and builds
  each itself (primitive_color 8.3 s, filter_blur 0.8 s), and logs no "precondition failure" (icon8: one per refusal). The
  same rows are still blank (Bluetooth, Battery, Camera, Control Center, Home Screen, StandBy, Sounds, Focus, Screen Time, Passcode,
  Emergency SOS, Privacy & Security; General's AppleCare, AirPlay & Continuity, Picture in Picture, Dictionary, Legal…), so the
  archive refusal isn't the cause. `metal-archive=empty` stays off (harmless, no visible change). Next: the dynamic-icon render
  itself, i.e. what iconservicesagent's RenderBox pipelines (uber_fragment, primitive_image, filter_distance) draw: a
  `s9shot`-style readback of one of its render targets, or the log-gpu pipeline journal for those functions run through
  the Mac-side metal2vulkan CLI.
- **icon12 (2026-12-17, read-only): the blank icons are the ones iconservicesagent draws on the GPU, and they come out empty.**
  The whole icon cache was pulled over the dev shell (`tar` of com.apple.IconsCache, 231 files, `out/logs/icon12-cache/`) and decoded
  with `experiments/icons/isdata.py` (186 RGBA half-float, 42 BGRA8; contact sheets `sheet-f16-56.png`, `sheet-bgra-56.png`). The
  Settings-row icons that draw are all there as 56 px BGRA8 entries (Passwords, globe, Airplane, gear, sun, flower, bell, search,
  AirDrop, Accessibility, Appearance, Developer...). The blank rows (Bluetooth, Battery, Camera, Sounds, Focus, Screen Time,
  Passcode, Emergency SOS, Privacy...) have no entry, and one 56 px BGRA8 entry is fully transparent. Preferences finds 43-44
  icons as "Persistent store lookup ... full match"; iconservicesagent logs "Generating image ... Failed to identify recipe.
  Falling back to generic recipe ... t:no_colour" 8 times a boot, through RenderBox. So these are generated per request on the GPU
  and the result is empty (or dropped), not a missing asset: a metal2vulkan/Turnip render or readback fault in RenderBox's path.
  icon13 (same day, entry `xnu-ios27-sysmem`, Turnip renders every pass in system memory, iconservicesagent killed then Settings
  opened): the same rows stay blank (6 "Generating image"), so it isn't GMEM loads/stores. Next: what RenderBox does with the
  generated image (its readback: getBytes/blit to a buffer, or an IOSurface the CPU reads) and the translated uber_fragment /
  primitive_image / filter_distance shaders (log-gpu's journal through the Mac-side metal2vulkan CLI).
  icon11's log-gpu lines name no per-call work, only pipeline builds and 18 "heap texture refused: OutOfMemory(Heap)" a boot:
  the bridge answers heapTextureSizeAndAlign rounded to 64 KiB + 0x200 (82x82 RG16Float 0x10200, 82x82 RGBA16Float 0x18200, 88x89
  BGRA8 0x10200), so RenderBox's small automatic heaps (0x20000-0x70000) overflow and each texture is made on its own
  (NativeBridgeMetalFrontend.mm textureWithDescriptor:offset:, valid for type 0 heaps). Not shown to be the cause; a capture of
  RenderBox's render target and its readback is the tool still missing.
- **icondump1 (2026-12-18, gpu bundle 0062, entry `xnu-ios27-icondump`, `experiments/icons/dump.sh`): the GPU is not at fault; the
  icon cache holds old blank renders.** `metal-dump=icon` dumps iconservicesagent's render targets into the syslog (`s9dump` lines).
  All 7 "Generating image" requests came from SpringBoard (its live Calendar/Clock icons), none from Preferences, and their final
  surfaces are full images (alpha mean 0.94-1.0). Preferences asked the store for 44 icons and got 44 "full match". In icon12's
  copy of the cache, the one fully transparent 56 px entry (`E1A33C09...isdata`, written 2026-12-14 16:52) is referenced 90 times
  in store-source-registry.map; every other image has at most 6. Equal images share one file, so each blank row's icon was rendered
  empty on 2026-12-14, before s9-gpu-grant-map.patch (icon6, 2026-12-16) gave the agent a working GPU, and the store has served
  that result since. This corrects icon10's and icon12's reading ("generated per request on the GPU"). The types themselves
  (MobileCoreTypes.bundle, ISGraphicIconConfiguration) are declared alike for drawn and blank rows.
  The reset was approved and done on 2026-12-19 (next entry): the stale cache was real, but it was not the only fault.
  (The run sat in iOS until it was ended by hand the same evening: it was started with KEEP=1, which turns early ending off. Don't
  pass KEEP=1 with a SHELL_SCRIPT.)
- **iconreset1 and icondump2 (2026-12-19): every tile is back; some still lose their white symbol.** `experiments/icons/reset.sh`
  moved LaunchServices' icon cache aside (the kernel's "iconreset" now takes the first free name, here `com.apple.IconsCache.s9old2`)
  and rebooted; the rebuilt cache has a coloured tile on every Settings row. Bluetooth, Battery, Camera, Control Center, Sounds and
  some others have a tile with no symbol, and the set differs from 2026-12-14's (not at random: see icondump4 below). icondump2
  (`experiments/icons/privacy.sh`) has it in two places, both where a texture gets its pixels from the CPU: CoreImage's first kernel
  (`ci_clampRect_premul_srgb_to_linear...`) reads an empty source, or CoreImage's result is good and RenderBox's mask pass reads an
  empty `rb:cgimage-texture`. Icons cached without a symbol stay so until the cache is reset again (a #30 write, ask); pages never
  opened render fresh, so a fix can be tried without one.
- **icondump3 and icondump4 (2026-12-19, gpu bundles 0063 and 0064): the cause of the missing symbols is a wrong answer in the
  bridge, not a race.** The dump now has the CPU side ("dump cpu:", the bytes of small textures as they are bound) and every texture
  asked of an IOSurface ("dump surface:"). The symbol's CGImage is all zeros before RenderBox binds it, because CoreImage skipped a
  step: its first kernel has no source, or its last one is never encoded. It asked for no surface texture there, and the bridge refused
  none. All 22 sizes fit one rule: it fails exactly when `width * 4` rounds to a different row at 32 than at 64 (40 texels: 160 and
  192). CoreImage's `SurfaceIsRowBytesAligned` checks a surface's row against the device's `iosurfaceReadOnlyTextureAlignmentBytes`
  and `iosurfaceTextureAlignmentBytes` and goes on without the surface when it fails. The bridge answered the GPU's linear pitch (64)
  for the first and nothing of its own for the second; metal2vulkan takes a surface's rows at any multiple of 16. Bundle 0065
  answers 16 for both. `experiments/gpu0041/stage.sh OLD NEW` stages a built plugin and `experiments/icons/probe.sh OLD NEW NAME`
  copies it to #30 and runs `pages.sh` (PAGES="name:place ...") on pages whose icons were never drawn.
- **icondump5 (2026-12-19, gpu bundle 0065, on #30): the symbols are FIXED.** Every icon on the Screen Time page, none drawn before,
  has its symbol; 0 of the 69 small CPU-filled textures were empty; 4 surfaces with rows of 96, 160 and 288 bytes (a multiple of 32
  but not 64) got their textures, where no such surface was ever asked for before. Both selectors changed at once, and which of
  CoreImage's two checks reads which was inferred, not read from its code. Icons cached before 0065 (Bluetooth, Battery, Camera,
  Control Center, Sounds, ...) stayed blank until the cache was reset again.
- **iconreset2 (2026-12-19, approved): the icon problem is closed.** The cache was moved aside once more (`com.apple.IconsCache.s9old3`)
  under bundle 0065. Every sidebar row down to Developer, every General row on screen and the first home screen page have complete
  icons. An install that only ever ran 0065 or later needs no reset. The old caches (.s9oldN) are still on #30, unused.
  `reset.sh` now also takes a picture of the sidebar's lower half and of the home screen. timed-run.sh exits 1 in such a run because the
  second boot leaves no XNU log in pmsg (iconreset1 too); that is not a failure.
- **Source check (2026-12-19):** the 29 recorded Mesa patches and the 14 metal2vulkan bridge patches, applied to clean copies of the
  pinned commits, give exactly the trees bundle 0065 was built from. The Rust crate versions were the one thing not recorded: the
  bridge's `Cargo.lock` lay only in the git-ignored `build/adreno-metal-bridge/`, so a later clone could have taken newer crates. It is
  now kept as `UniXNU/drivers/AdrenoMetal/bridge/Cargo.lock`, and `build-adreno-metal-bridge.py` copies it in and builds with
  `--locked`. Compiling the bridge crate again that way gave the same library byte for byte. Then a fresh clone with the uncommitted
  changes built INSTALL.md section 4's steps 3 to 5 to the end (payload, package, EFI loaders). Against bundle 0065, one Turnip
  object of 557 had different code: isaspec's `encode.h`, whose lines came in a random order (Python set order).
  `build-turnip-darwin.py` now sets PYTHONHASHSEED=0, and two separate builds generate the same files; that changes Turnip's source id,
  so 0066's driver differs from 0065's in this. The clone's build wasn't booted. Four repositories hold uncommitted work: this one, UniXNU, and
  its submodules `drivers/AdrenoMetal` and `drivers/GopFramebuffer`; commit the submodules first.
- **Bundle 0066 (2026-12-19, ON #30): the current source, repeatable Turnip build included.** Built after deleting `build/mesa-tu` and
  `build/mesa-tu-ios27` (ninja keeps old generated files: a tree from before the PYTHONHASHSEED change needs that once).
  m4-ios27-icons66: every Privacy & Security icon complete, 0 of 128 small textures empty, no surface refused. m4-ios27-user66
  (everyday entry): Settings 15.2-21.9 frames/s, the home screen 23.6, as with 0061 (14.7-21.2, 24.1-25.3). No GPU hang, restart
  or fault in either run.
- **Next:** pair an accessory (one the owner offers; pairing could take it from the device it's paired to). Bluetooth audio
  waits on the audio work below. Then `/dev/btwake`,
  a faster UART rate, and sleep (the RX poll runs every 10 ms while idle).
- **bt3's recipe** (from `u-boot/drivers/serial/serial_msm_geni.c` and `drivers/clk/qcom/clock-sdm845.c`, both in this repo):
  - The RCG at GCC 0x17754 (CMD, CFG +4, M +8, N +0xc, D +0x10) gets 7.3728 MHz: source GPLL0 even (CFG source 6 << 8), M 384,
    N 15625, MND width 16, dual-edge mode (`clk_rcg_set_rate_mnd`), then the update bit in CMD.
  - Oversampling is 32, halved on QUP 2.5 or later (wrapper 0's HW_VER at 0x8c0000 + 4). The divider is 7372800 / (baud x
    oversampling), written with SER_CLK_EN to SER_M_CLK_CFG 0x48 and SER_S_CLK_CFG 0x4c.
  - Then the packing configs, TX/RX trans and parity configs, and word lengths (`geni_serial_init`).
  - For the loopback, SE_UART_LOOPBACK_CFG (Linux: 0x22c, 3 = TX to RX and RFR to CTS).
  - Send a few bytes with M_CMD UART_START_TX and TX_TRANS_LEN, and receive with S_CMD UART_START_READ from RX_FIFO.
- **Next layers:** (bt3) configure the engine as in U-Boot's `serial_msm_geni.c` at 115200 8N1, with SE6's RCG set for the
  baud clock, and run a loopback (no pins); (bt4) mux 45-48 to function 1 and drive BT_REG_ON. That needs an SPMI *write*,
  through the owner channel, not the observer the buttons use. Then send HCI_Reset and read the Command Complete.
- **First test, before iOS is involved:** the UART driver alone sending HCI_Reset and reading the Command Complete (logged by
  the kernel), as the light sensor's stack was brought up one layer at a time.

## Audio: the path (2026-12-14, research only, nothing built)

- **What's known (Linux on this phone, root `README.md` "Audio"):** headphones, mics and speakers all work under mainline.
  The ADSP firmware is Samsung's, on the modem partition (`/vendor/firmware-modem/image/adsp.mdt` + `.b00`-`.b16`, joined by
  `pil-squash.py`). The ADSP is up at 0.92 s, APR finds the audio domain, SLIMbus comes up, and the WCD9340 codec answers
  (chip id 0x108). The speakers are two MAX98512 amps on a bit-banged I2C bus (GPIO 62/63) over quaternary MI2S; the driver is
  this repo's patch `0012`.
- **UniXNU's audio path** (`UniXNU/docs/porting/power.md`, UniXNU-sheng's AdspProbe.cpp, AudioProbe.cpp, ShengAudioService.cpp,
  ShengAudioPlugIn.c) is for SM8550's AudioReach/GPR firmware. SDM845's ADSP speaks the older APR protocol (q6afe, q6asm, q6adm),
  so only the shape carries over: the DSP loader and GLINK transport, a kernel stream engine, and an audio server plug-in for iOS.
- **Layers, in test order (each one logged from the kernel before the next, as Bluetooth was):**
  1. ADSP load and start: PIL through TrustZone (SCM PAS init image / mem setup / auth-and-reset), SMEM, SMP2P handshake.
  2. GLINK over SMEM to the ADSP, then APR: register, and see the four services answer.
  3. MI2S out to the speakers: the MAX98512 pair on I2C (registers from `0012`), q6afe port start on quaternary MI2S, a
     q6asm stream with a test tone. That's the shortest path to sound; it doesn't need SLIMbus or the codec.
  4. SLIMbus (NGD) and the WCD9340 for the 3.5 mm jack and the mics.
  5. iOS: an audio server plug-in (as sheng's) with one output device, then the HAL routing.
- **Size:** several sessions. Layer 1 is the riskiest (TrustZone calls on Samsung's TZ); the Linux boot shows the calls it
  accepts.
- **Layer 1 inputs (checked 2026-12-14):** the firmware is 18 files, 14 MB (`/vendor/firmware-modem/image/adsp.mdt`, `.b00`-`.b16`,
  root-only; `.b12` is absent). That's small enough to embed in the kernel as the GPU and Bluetooth firmware are
  (`build-sdm845-ufs-probe.py`'s firmware list, pulled by `install/pull-firmware.sh`), so no #30 write is needed. The PAS
  sequence already runs on this TZ: `Sdm845GpuProbe.cpp`'s zapLoad (init_image with metadata in a low reserved region,
  mem_setup, segment copy, auth_and_reset) is the template; the ADSP is PAS id 1, its region mainline's `adsp_mem`.
- **adsp1 (2026-12-14): layer 1 works, the ADSP runs.** Rather than embedding its firmware, `Sdm845Slpi.cpp`'s SLPI loader is now
  generic (`PasImage`, `startPas`, `startFrom`): the ADSP (`s9adsp=2`, entry `xnu-ios27-adsp`) is read from the modem partition
  itself, `/dev/disk0s17` (sda17 in Lineage; FAT16, 16 KiB clusters), as the SLPI is from apnhlos. The image links at 0x8c500000
  and spans exactly 32 MiB, so it goes to 0x97800000 (UEFI's "Samsung Reserved 6", mainline starqltechn's `adsp_mem`); its
  metadata (7644 bytes) to 0xaa1c0000 (S9Log's UFS_DMA reserve, past the SLPI's FastRPC buffer). `.b12` and `.b17` are absent
  because those segments are zero-fill only. Result: QMP load_state 0, init-image, mem-setup, 16 segments and auth-and-reset all
  0; at the first look (t+0 ms) the APPS<->ADSP SMEM partition (hosts 0/2) already held SMP2P item 443 ('$SMP'), GLINK's
  descriptor 478 and its 16 KiB FIFO 480. iOS ran 8 min 41 s with SpringBoard and backboardd up and no reset (the SLPI needed
  no hyp assign to run either; its XPU reset came only with FastRPC), and only the GPU's routine lines matched "fault".
  When both `s9slpi` and `s9adsp` are set the ADSP starts first (`gAdspBusy`): one PAS sequence and one QMP message at a time.
- **Layer 2, GLINK and APR (2026-12-14, apr1, adsp2-adsp5; `s9adsp=3`, entry `xnu-ios27-adsp`).** Stage 3's link (`Link`,
  `glPoll`) now takes the remote's SMEM host, kick bit, log tag and channels; the ADSP's runs on hosts 0/2, kicked through APCS IPC
  bit 8 (`adspLinkRun`).
  - apr1: **GLINK works**: version handshake, and the ADSP opens `fastrpcglink-apps-dsp`, `glink_ssr`, `IPCRTR`,
    `LOOPBACK_CTL_LPASS`, `apr_audio_svc` and `apr_apps2`. `apr_audio_svc` opens both ways. q6core's
    AVCS_CMD_ADSP_EVENT_GET_STATE (0x1290c, svc 3, APPS domain 5 -> ADSP 4) is sent once a second: the ADSP's GLINK consumes
    each one (rx-done) but **APR never answers**.
  - adsp2: IPCRTR opened too and every QRTR packet logged: hello from node 5, then **nothing in 5 minutes**: no servers
    announced (the SLPI announced 9 at once), no lookups.
  - adsp3: a service locator (QRTR 64, version word 0x101) from the phone's own `adspr.jsn`/`adspua.jsn` (modem partition
    `image/`, copied to `out/firmware/adsp/`): msm/adsp/root_pd and msm/adsp/audio_pd, instance 74. Announced; never asked.
  - adsp4: the ADSP's SMP2P item 443 had **no entries**; SMEM item 423 holds only the firmware's "SFR Init: wdog or kernel error
    suspected." placeholder (not a crash).
  - adsp5: our SMP2P item 429 ("master-kernel", pid 0 -> 2, kicked through IPC bit 10, as mainline's smp2p-lpass): the ADSP
    then added "smp2p" and "slave-kernel" = 0x6, **ready and handover**. Still no QRTR service and no APR answer in 30 s.
  - adsp6: `glink_ssr` and `fastrpcglink-apps-dsp` opened too (as Linux's qcom_glink_ssr and fastrpc drivers do), run past
    5 minutes: all four channels open, SMP2P ready + handover, and still **no QRTR service, nothing on either new channel, no
    APR answer** (60 get-states). Everything Linux's kernel does for the ADSP is now done here except PDR, which needs the
    ADSP's servreg notifier (QRTR 66) that it never announces.
  - Linux's own log (`linux-s9plus/out/ubuntu-audio/audio.txt`, 2026-10-30) gave the target: 55 ms after "adsp is now up",
    PDR's indication from msm/adsp/audio_pd and APR's services 3, 4, 7 and 8. So the ADSP announces at once there.
  - adsp7: per-channel counts showed **IPCRTR with no ADSP intents and our 3 QRTR sends pending**: our table of the remote's
    intents had 48 entries, and the ADSP advertises 48 on apr_audio_svc alone, so IPCRTR's were dropped. The ADSP never got our
    hello reply or the locator, which is why it stayed silent.
  - **adsp8 (2026-12-14): layer 2 works.** With 256 entries (`remote[256]`, and a log line if it ever fills): the ADSP announces
    7 services (769, servreg notifier 66 instance 74, ssctl 43 instance 20, 15 x2, 51, 24), asks our locator for "avs/audio"
    (answered msm/adsp/audio_pd, 74) and for "tms/pdr_enabled" and "tms/pddump_disabled" (none, as mainline), and **APR
    answers**: AVCS get-state 1 (ready) at the first ask; AVCS_GET_VERSIONS lists 9 services: 3 (core), 4 (AFE), 7 (ASM),
    8 (ADM), 9, 10, 11, 12, 13. This is what mainline's q6core/q6afe/q6asm/q6adm talk to.
- **Layer 3, a tone from the bottom speaker (`s9adsp=4`, in progress, no sound yet).** The kernel side is in
  `package/Sdm845Audio.cpp` (amplifiers, MI2S pins, the SMMU bank, the sine buffer) and `Sdm845Slpi.cpp`'s `toneStep` (APR as
  mainline's q6afe/q6adm/q6asm send it, then 120 writes of 4800 bytes). What each run found:
  - amp1 (`s9amp=1`, read only): both MAX98512s answer on the bit-banged bus, revision 0x41, shut down.
  - tone1: amps set up as `0012` (I2S, 16-bit, 48 kHz, 0 write failures); MI2S pins 58-61 to function 1, 8 mA; SID 0x1821 had
    no SMMU group, now SMR 8 -> context bank 43, identity-mapped. AFE's clock command: no answer.
  - tone2: ASM's memory map answers (status 0, a map handle); every AFE command (stop, clock, I2S config, start) and ASM's
    stream open do not.
  - tone3: the QMI clients Linux runs: PDR listener for msm/adsp/audio_pd (state 0x1fffffff, up) and the SLIMbus service 769
    (select instance 0 with the ADSP as master, power on): both answer result 0. AFE still silent.
  - tone4: AFE probed with DEVICE_STOP every 3 s for 5 min: never answered; `apr_apps2` opened, nothing on it.
  - tone5: **the SLIMbus satellite works**: the APPS NGD (0x171c1000) enabled in register mode (no BAM), the ADSP's
    MASTER_CAPABILITY arrives, REPORT_SATELLITE goes back, and the NGD gets a logical address (status 0x240e), as Linux's
    "SLIM SAT: Rcvd master capability". AFE still silent.
  - tone6: ASM's stream open sent before any AFE command: still no answer; ADM's device open answers (status 0, COPP 0),
    its matrix map doesn't. AVCS_CMD_GET_FWK_VERSION answers.
  - tone7: FastRPC's channel left unacknowledged, which is what Linux does when no driver claims it (`qcom_glink_rx_open`
    sends no open-ack): no change.
  - tone8: the apps SMMU's global fault registers: no fault, no unmatched stream.
  - So far: the services that answer act at service level (core, ASM memory map, ADM device open); the two that never answer
    (AFE, ASM stream open) are the ones that build module chains. Under Linux on the card (`linux-s9plus/out/ubuntu-audio`)
    AFE did work: the WCD9340 enumerated on SLIMbus 50 ms after the satellite, and each stream re-powered SLIMbus (a new
    master capability) and opened the codec's SLIMbus ports.
  - tone9: the WCD9340 powered as Linux's wcd934x driver does: LN_BB_CLK2 voted on by RPMh (`lnbclka2` at 0x4c100, +4 = 1,
    reads back 0x80000001) and reset GPIO 64 driven low then high. No change: AFE and ASM's stream open still never answer,
    and nothing new arrives on the NGD.
  - tone10/11: the codec's logical address asked of the manager (SLIM_USR_MC_ADDR_QUERY over the NGD's registers): it is
    on the bus, 0xcf, and its interface 0xce, as Lineage logs them (`slimbus:1 laddr:0xcf`). The enumeration address is
    hex: `slim217,250` is manufacturer 0x217, product 0x250, bytes `00 01 50 02 17 02` (tone10 sent it decimal and got
    all-zero replies, "absent").
  - tone12: the first audio command held back 120 s after bring-up (Linux sent its first at playback): no change.
  - tone13: the NGD polled for the whole run: the ADSP sends the satellite nothing when AFE is asked.
  - Ruled out as well: sysmon (Linux sends the ADSP SSCTL events only for other subsystems already up, none on the card);
    the ADSP's load address (already Lineage's 0x97800000, the log line prints the link address); the SLPI (not started
    by this entry).
  - **Lineage for comparison** (its debugfs `ipc_logging`: `apr`, `171c0000.slim`, `lpass_IPCRTR`, `lpass_smem`,
    `glink_ssr`, read as root): the same GLINK channels, except that it opens `LOOPBACK_CTL_APSS` and never opens
    `apr_apps2` locally; it negotiates GLINK features 0x4 (tracer packets) where mainline and we use 0x1; it serves the
    ADSP diag over QRTR (service 0x1001, instance 0x40, busy at boot) and services 0x1c, 0x31, 0x41d, and is a client of
    service 24; its SLIMbus satellite is the same (master capability at 9.87 s, then runtime suspend/resume per use). Its
    first APR packets are 20, 484, 164, 60, 64, 48 and 56 bytes, 0.7 s after the ADSP is up, all answered: setup Linux
    on the card never sent, and its AFE worked anyway.
  - **tone14-tone19, the ADSP's own log:** Sdm845Slpi.cpp serves diag at QRTR service 0x1001 (control 0x40, data 0x42),
    sends features 0x2841 (mask support, apps HDLC, mask centralization, sockets), real-time mode, and one VALID F3 mask per
    SSID range the ADSP reports (control 24). The ADSP then sends text F3 messages (0x79) and QShrink ones (0x92: format
    hashed, the text not in adsp.mbn, but the arguments readable). They showed AFE running every command to the end
    (DEVICE_STOP on 0x1006; i2s config 48 kHz, 2 channels, 16-bit; the MI2S registers set) and its replies never arriving.
  - **The cause (tone20):** our APR hdr_field said APR_MSG_TYPE_CMD_RSP (1), not SEQ_CMD (2) (mainline apr.h). The ADSP
    ran each command but sent no APR_BASIC_RSP_RESULT, so only commands with a reply opcode of their own (memory map,
    ADM open, versions) were ever answered. With 2, every step answers status 0 (tone22): memory map, ASM open, AFE
    probe, clock, I2S config, AFE start, ADM open, matrix map, media format, run.
  - **The reset at the first write (tone20-tone23):** the ADSP takes an address's top 32 bits as the stream's low SID bits
    and translates only the bottom 32 (the S9 tree's msm-audio-ion: smmu-version 2, smmu-sid-mask <0 0xf>). A buffer at
    0x10b0d0000 was read as stream 0x1821, address 0x0b0d0000, unmapped, and the phone reset. Sdm845Audio.cpp now maps
    the buffer's 1 GiB at IOVA 0 (block 0 of SID 0x1821's table) and hands the ADSP (pa & 0x3fffffff) | 1 << 32.
  - **tone25:** 120 writes of a 1 kHz sine done with status 0, both amplifiers on (global 0x1, amp 0x81), no SMMU fault,
    AFE stopped cleanly. Whether sound came out is not confirmed by ear. The owner then asked for no more sound tests.
    Every boot runs its CPUs at 72-76 C for the first minutes (all runs back to adsp1, slpi10 and sleep1 alike) and
    settles to 50-65 C by 5-10 minutes, so tone25's 76 C at 160 s was not the audio code. Still, toneStep's 10 ms tick,
    NGD polling and the diag flood stay on after the tone; they should stop with it before this goes near a daily entry.
  - **Sleep in tone25 (s9dispoff=1):** the owner saw a blinding white and green screen when the phone slept, and the phone
    got hot: the sleep2 blur, worse. s9dispoff sends only DCS display-off (0x28) while the DSI link and frames go on;
    sleep3 had looked black. s9dispoff is not in xnu-ios27-daily-gov.
  - **sleep4, s9dispoff=2 (Sdm845Backlight.cpp's panelSleep):** display off then sleep in (0x10), each behind level-1 test
    key 0x9f (the S9 tree's panel off command and mainline's s6e3ha8 disable), and sleep out (0x11, 120 ms) then display on
    to wake; the panel stays powered, so nothing is re-initialized. The power mode (DCS 0x0a) read back 0x08 while dark
    (asleep, display off) and 0x9f lit, over two clean wakes. Not yet confirmed by eye that the dark screen is black and
    cool. xnu-ios27-user and xnu-ios27-sleep carry s9dispoff=2 now. Its CPUs ran 70-76 C at 150-180 s, the usual early-boot level.
  - **sleep5-sleep7 (`xnu-ios27-user`, then `xnu-ios27-sleeptest` with `s9fakepwr=150`, Sdm845Buttons.cpp's four
    kernel-made Power presses):** every dark period reads back 0x22080803 (display off, sleep in) and every lit one
    0x229f9f3f. The battery current can't tell the states apart while the cable is in and the battery full (the
    charger feeds the phone; it reads about 0 mA throughout). The "self-wakes" (about 45 s after a lock, and at
    the end) were the runner's own Home presses: `experiments/user/long.sh` runs `s9hid menu` over dev-ssh (pids 425,
    447, 924 in the klog, each followed by `request_power_change ... powerstate 1`), so they are not a sleep bug.
    sleep8 (`QUIET=1` in long.sh: no Home presses, no apps, no shots): no s9hid at all, and the screen follows the presses as
    iOS does on a real phone: lock goes dark; a press on a dark lock screen lights it and it times out back to dark about
    10 s later (so presses 3 and 4, landing on an already dark screen, read as on-then-off). Every dark period reads back
    asleep. **Seen by eye 2026-12-16 (icon4, s9dispoff=2):** "black onscreen mostly with minor flashes of soft light", no
    white/green. The panel read asleep (0x22080803) through 08:18:14-08:18:34 with no wake logged. The flashes aren't explained
    yet: the DPU keeps sending frames to the sleeping panel (nothing stops them at display-off), which is the first suspect.
    **sleep9-11 (2026-12-16): fixed, `s9dispoff=3`, now in the everyday entry.** sleep9 stopped the INTF timing engines at
    0xae6a000, 0x1000 short of the INTFs (DPU block offsets count from 0xae01000), and the phone reset at the first dark.
    sleep10 at 0xae6b000: no INTF on and frame counts 0, so the panel is in command mode. sleep11: pingpong 0's AUTOREFRESH_CONFIG
    (0xae71030) is 0x80000002, the firmware's autorefresh pushing the frame every second TE, so the asleep panel got ~30 frames a
    second. It's now cleared after sleep in and restored before sleep out: 5 darks, 4 wakes, swaps and retirements carried on
    after each wake (199 -> 233 -> 269), SpringBoard and backboardd never restarted. **Seen by eye (the owner, sleep11):
    "the screen stayed black this time, no flashes".** That check covered the dark only, not the wake.
    **2026-12-22: the wake never worked.** The owner pressed Power (4 presses logged) and the panel stayed black in uw6, while iOS drew a 99 % lit
    page and the panel reported sleep out, display on (0x0a reads 0x9f, the same as when it's lit). The two everyday entries now have
    `s9dispoff=4`: the panel never sleeps. `s9sysctl -w 'debug.s9panel=COMMAND'` (root) sends panel commands live (Sdm845Backlight.cpp).
    **Live tests, the owner watching (uw7, uw8):**
    - Sleep out with the frames left running: black. With compression mode (07 01) and the short start-up packets: black, some short white
      flashes (the owner first answered "picture is back", then corrected it, probably for this one).
    - Reset pulse and Samsung's whole start-up with the DSC table (`panelInit`, "i 3"), level 493: **the picture came back** (0x0a read 0x9d).
    - The same from the Power button: white and green flash while fading out, then black on every wake (0x0a read 0x9c), and "i 3" at level 493
      no longer helped. Only a reboot did.
    - **Low levels show white with green in the middle:** also seen in the boot, where iOS holds level 8. So `gLowest` = 64 now (64 itself isn't
      checked by eye), and iOS's own dimmest slider settings end there too.
    - The phone got warm in these tests (battery 39.5 C, CPU 48 C); the run was ended.
    **2026-12-22, uw18-uw20: solved, `s9dispoff=5` in both everyday entries.** On sleep the panel's own supplies are cut (S2DOS05 EN bits 0, 3, 4)
    and each wake is a full start-up. What the tests showed:
    - uw18: with the supplies cut but 0x51 still doing the dimming, the wake was lit but white with a green column (photo, at level 64), and
      black in a second try.
    - Lineage's device tree has this panel (AMB622NP01). Samsung's driver doesn't dim with 0x51: it shortens the time each row is lit (AID, register
      0xb1, 0x00c brightest to 0xb74 at 2 nits, latched with 0xf7 0x03). `writeAid` does that now, with 0x51 left at the top and 0x53 at 0.
      `s9backlight-aid=0`, or debug.s9panel "d 0", goes back to 0x51.
    - The light-supply chip answers "is the panel lit": S2DOS05 (0x60) status register 2 reads 0xff with the light supply up, 0x1f in panel sleep
      and 0x06 with the supplies cut. debug.s9panel "q" prints its registers. After each wake `lightUp` checks it and starts the panel again once
      if it's down (not needed so far). It doesn't say whether the picture is right.
    - Register 0x0e (the light supply's short cut-off) is raised to 0x66 at each wake, as Lineage does. A control wake with it left at 0x06 lit
      the supply too, so this was **not** the cause.
    - **Seen by eye (uw19):** lock screen shown properly after a full power cut, and the picture came back on the owner's own Power press (one
      in the log). By log only: 3 simulated presses in uw19; in uw20, a cold boot with the entry's own `s9dispoff=5`, 7 sleeps (auto-lock
      included) and 6 wakes, none with the light supply down; the run ended with the panel asleep.
    - Not separated: whether the dimming change alone fixed it. Not checked by eye: white or green at the lowest brightness, and in the
      boot. `gLowest` is still 64, so the slider's bottom end does nothing below that.

## Touchscreen: the chip set up as Samsung does (2026-12-22, uw21: works in 110 s of steady use)

- **Lineage's chip, read over I2C (`i2ctransfer`, reads only):** TOUCH_FUNCTION (0x30) = 0x61 (touch, palm, wet), TS_STATUS (0xaf) = 00 02 01 00,
  STATEMANAGE_ON (0x8e) = 1. iOS had 0x01, 00 02 01 02 and state management off (`s9touchfix=1`).
- **The suspect:** in uw19, when the owner picked the phone up, iOS got up to four fingers at once, three of them lifting together at x 4063-4095 (the
  curved right edge): a hand around the phone. With a hand's contacts down, a tap is a multi-finger touch to iOS. This isn't proven, and it doesn't
  explain the quiet minutes of touch4-9.
- **Changed in `Sdm845TouchProbe.cpp`, following Samsung's public sec_ts (`ananjaser1211/Apollo`):** TOUCH_FUNCTION defaults to 0x61 (`s9touchfunc=1`
  goes back); a contact the chip marks as a palm (type 5) is kept from iOS until it lifts; after the chip's own reset (event 09 00 20) sensing is
  started again; a full event queue lifts all fingers. The log's finger lines now give type, size and pressure.
- `xnu-ios27-user` no longer has `s9touchfix=1` (args 1010 characters).
- **uw21, no finger:** the register reads back 61 00, the idle status is Lineage's 00 02 01 00, and screen sleep and wake still work.
- **uw21, the owner's first session: "Reliable now".** The log has about 25 s of touching (712-737 s): 22 finger-downs, 0 read errors, 0 chip resets.
  **Too short to call it fixed:** touch4-9 also worked for 15-40 s before the chip went quiet. No contact was marked as a palm, so that filter
  hasn't acted yet; one at the left edge (430,3676, size 45 x 13) looks like a hand but came as type 0.
- **uw21, second session: "Still works".** Touch frames in every 10 s report from 862 to 972 s (1,322 frames), 0 read errors, 0 chip resets, 0 palms.
  The old fault always came within 40 s of touching, so running the chip in Samsung's normal mode is the likely fix. Not separated: the 0x61 functions
  against state management left on. The palm filter still hasn't acted.
- **If it comes back:** look for the last finger-down, `chip resets`, and edge contacts still down.

## Modem, for cellular and GPS: the path (2026-12-14, research only, nothing built)

Both cellular and GPS need the modem DSP (MSS, Hexagon v65) running first; nothing in UniXNU starts it yet. Read from the
Lineage device tree (`hwinfo/running.dts`, never committed) and the phone's modem partition (read-only, listing only):

- **Firmware**, on the same partition as the ADSP's (`/vendor/firmware-modem/image/`): `mba.mbn` (238 KB), `modem.mdt`
  with `modem.b00`-`b22` (about 59 MB; b13 and b17 absent), `qdsp6m.qdb` (the modem's QShrink database: it holds the format
  strings the ADSP's hashed F3 messages also lack, so it may decode modem diag). `install/pull-firmware.sh` would pull
  them as it pulls the ADSP's, into the git-ignored `out/firmware/`.
- **Memory:** `modem_region` 0x8e000000, 120 MB; `pil_mba_region` 0x96500000, 2 MB.
- **Loader:** `qcom,pil-q6v55-mss` at 0x4080000 with `qcom,pil-self-auth`, i.e. not the PAS path the ADSP and SLPI use. The
  MBA is copied in and started, then authenticates the modem's headers and segments through the RMB registers
  (`rmb_base` 0x4180000) — mainline's `qcom_q6v5_mss.c` (`sdm845_mss`) is the model: halt registers in TCSR (0x1f63000,
  0x1f65000, 0x1f64000), `restart_reg` 0xc2b0000, `pdc_sync` 0xb2e0100, `alt_reset` 0x4180044, PDC offset 9, an AOP
  message on start (`qcom,signal-aop`), CX/MX/MSS rails at level 0x181 over RPMh, eight GCC clocks (xo, iface, bus, mem,
  gpll0_mss, snoc/mnoc axi, prng), the memory protection id 0xf (hyp assign of the modem region, which SCM must do).
  Interrupt SPI 266; SMP2P entries 0x100 (err fatal 0, ready 1, proxy unvote 2, stop ack 3, shutdown ack 7) and 0x101
  (force stop 0, stop reasons 4-5).
- **After it runs:** GLINK on the modem edge, QRTR, then QMI services: NAS/WDS/UIM/DMS for cellular, LOC for GPS. That is
  the smaller half. The bigger one is iOS: CommCenter and locationd expect Apple's baseband protocol and its GPS chip,
  so each needs a bridge from QMI, much as Bluetooth needed bluetoothd fixups. The modem's NV (`modemst1/2`, `fsg`, EFS)
  must never be written.
- **Pulled (2026-12-14, read-only, adb root then unroot):** all 24 files into the git-ignored `out/firmware/modem/` (65 MB).
  `modem.mdt` is a 32-bit ELF of 24 program headers: the hash segment (type 0, flags 0x2200000), then 22 loadable
  segments linked at 0x8e000000-0x95800000, exactly the 120 MB `modem_region`, entry 0x8e000000. Segments 13, 17 and 23
  are zero-fill (no file bytes), which is why b13 and b17 are absent; it loads in place, no relocation.
- **Order:** pull the firmware (done) → MBA load and RMB handshake in a test entry → modem segments → SMP2P ready →
  QRTR service list over the modem edge (as the ADSP's in Sdm845Slpi.cpp) → QMI LOC position fixes in the kernel log →
  only then any iOS side. Camera is separate (CAMSS, the IMX345/S5K2L3 sensors over CCI, ICP firmware) and later still.

### The modem runs (2026-12-15, mss1-mss6; test entry `xnu-ios27-mss`, boot-arg `s9mss=`)

`package/Sdm845Modem.cpp` (registers, rails, clocks, reset) and `Sdm845Slpi.cpp` (`mssThread`, `mssLoad`: firmware off
the modem partition, TrustZone calls, the RMB handshake) follow mainline's `q6v5_mba_load` and `q6v5_mpss_load` for
`sdm845_mss`. Each stage is a `s9mss` value; nothing is written to the modem's NV, and the firmware is read in place
from `/dev/disk0s17` (`image/mba.mbn`, `modem.mdt`, `modem.bNN`).

- **mss1/mss2 (`s9mss=1`/`2`, read-only):** the bootloader leaves the MSS config clock running, the restart and PDC
  resets clear, the AXI halts idle, the bus and SNOC/MNOC clocks off; QDSP6SS shows the core stopped (BOOT_CORE_START 0)
  and RMB is all zero but MSS status 0xc.
- **mss3 (`s9mss=3`):** CX, MX and MSS voted to their top level over RPMh (cmd-db `cx.lvl`, `mx.lvl`, `mss.lvl`; the
  level table ends at the first zero after index 0, so 8, 5 and 8 levels), prng voted, iface/snoc on, the alt reset
  pulsed, bus/mem/gpll0_mss/mnoc on. No faults.
- **mss4 (`s9mss=4`):** `mba.mbn` copied whole into 0x96500000, `load_state modem on` to AOP, the modem region and the
  MBA region assigned to MSS_MSA (VMID 15, read-write; both calls return 0), RMB_MBA_IMAGE set, QDSP6SS sleep clock
  on, BOOT_CORE_START and BOOT_CMD: the boot FSM finishes in 1-2 us, the PBL reports 1 (success) after 71 ms, the MBA
  2 (XPU unlocked, scribbled) a millisecond later. Then an SError panic ("Unhandled implementation specific error"):
  the QDSP6SS and TCSR reads that followed. Once the MBA runs, only RMB is the AP's; mainline reads nothing else.
- **mss5:** without those reads the MBA sits at status 2 for a minute; no panic.
- **mss6 (`s9mss=5`):** `modem.mdt` whole (8028 bytes: header, 24 program headers, hash segment packed after them) at
  0xaa1d0000 (S9Log's UFS_DMA reserve, unused there), MSS_MSA's alone; RMB_PMI_META + command 1: status 3
  (authenticated) in 8 ms; metadata back to HLOS; the modem region taken back and shared (HLOS RWX, MSS_MSA RW); the
  22 loadable segments written at p_paddr - 0x8e000000 (zero-fill for 13, 17, 23), RMB_PMI_CODE_START + command 2 after
  the first and RMB_PMI_CODE_LENGTH after each; the region MSS_MSA's alone; status 4 (authentication complete) after
  664 ms. The modem image runs; RMB stays at 4 for a minute and the phone stays up.
- **The SCM page** for every assign-mem is 0xaa1f0000, also in the UFS_DMA reserve; `mssAssignVm` takes source and
  destination VMID lists.
- **mss7 (`s9mss=5`):** the modem's own SMEM items appear on the APPS<->MODEM partition (host 1): its SMP2P item 435
  (16 entries, none valid) and GLINK's descriptor 478 and FIFO 480.
- **mss8 (`s9mss=6`):** our SMP2P item 428 ("master-kernel", APCS IPC bit 14), our FIFO 479 and GLINK's version on IPC
  bit 12 (`mssLinkRun`, the SLPI's GLINK/QRTR code; its QRTR lines read "s9slpi: qrtr:"). GLINK comes up and the modem
  opens IPCRTR, glink_ssr and SSM_RTR_MODEM_APPS; QRTR hello from node 0; servers 66 and 43. Its SMP2P "slave-kernel"
  goes to 0x2 (ready), then 0x3 (err-fatal) within a minute: nothing serves rmtfs. The modem's `Link` is allocated at
  run time: a third static one pushed `__DATA` into a retained segment at prelink.
- **mss9-mss11: rmtfs, read only.** QMI service 14 (version 1, instance 0) on our port 0x4100, announced to the
  modem after its hello (`rmtfsRx`). The modem opens `/boot/modem_fs1`, `fs2`, `fsg`, `fsc`, `fsg_oem_1`, `fsg_oem_2`
  (the last two refused), asks ALLOC_BUFF for 2 MiB, then reads with RW_IOVEC. modemst1/modemst2 are found by IOMedia
  name and opened `FREAD` (`/dev/rdisk0s1`, `s2`); fsg and fsc sit on LUNs UniXNU doesn't publish, so their reads
  are zeros. **Every write is dropped and answered as done.** Two buffer lessons: 0x88f00000 (mainline's rmtfs_mem, in
  UEFI's "Removed Region") gets -2 from assign-mem (mss9); XNU's own RAM shares fine but RW_IOVEC's `phys_offset` is
  a 32-bit absolute physical address and XNU's RAM is above 4 GiB (mss10). The buffer is 0x9ba00000, the top 2 MiB
  of Samsung's `qseecom_region` (TrustZone apps' pool; UniXNU runs none), shared HLOS + MSS_MSA.
- **mss11: the modem boots fully.** It reads 4095 sectors of modemst1, then opens apr_voice_svc, apr_apps2,
  LOOPBACK_CTL_MPSS, DS and DATA1-4/11 and publishes about 45 QMI services: WDS 1, DMS 2, NAS 3, QOS 4, WMS 5, VOICE 9,
  CAT 10, UIM 11, PBM 12, LOC 16, SAR 17, IMS 18-ish (0x12 not seen), CSD, TS, PDC 36, DPM 47, DSD 42, and others. Its
  SMP2P "slave-kernel" holds 0x6 (ready + handover), never fatal. About 3 minutes in it writes 4096 sectors back to
  modemst2: dropped. No panic; the phone stays up and returns to Lineage.
- **mss12: QMI clients (states only).** From our port 0x4101 to the published DMS, UIM and NAS (`mssQmiSend`,
  `mssQmiRx`): DMS operating mode 0 (online already: no set needed); NAS serving system "searching", radio interface 8
  (LTE), network 2 (3GPP), signal -60 to -62 dBm; UIM card 0 state 2 (error), error 3 (no ATR), 0 apps. Lineage
  agrees there is no SIM (`gsm.sim.state` ABSENT), so the radio works and registration waits on a SIM in the tray.
  NAS sends indications 0x24 and 0x4e unasked.
- **mss13: GPS (`s9mss=7`).** QMI LOC: REG_EVENTS (position report and satellite info) and START (session 1,
  periodic) both answer success; the engine then sends position reports with session status 3 (timeout), about one
  per several minutes, and no satellite info at all in ten minutes. The phone sits indoors with no assistance data
  (no SIM, no network time, no position injection), so a cold start that hears nothing is expected; it doesn't yet
  prove the GNSS front end works. Coordinates are never logged. Next for GPS: the phone by a window or outdoors, or
  time and coarse position injected (LOC INJECT_UTC_TIME 0x38).
- **mss14 (2026-12-19): the GPS engine runs and searches.** `mssLocStart` now also gives the time (INJECT_UTC_TIME), asks for
  standalone mode and intermediate reports, reads the engine lock (it said 3, network-started sessions only) and clears it, and
  registers the engine and fix session events. The engine turned on and searched for 3-21 satellites in sessions that end in a
  timeout and start again, where mss13 got no satellite list in ten minutes. Which of the changes did it wasn't separated. In
  about 7 minutes it heard none (0 tracked, no signal strength). The phone was indoors. The S9's device tree has no GPS
  amplifier, regulator or pin on the AP's side, so a missing view of the sky is the likeliest reason, not proved.
  `experiments/modem/gps.sh` (SHELL_SCRIPT, entry `xnu-ios27-mss`, LOC_S= seconds) listens and ends the boot, at once when a fix
  comes.
- **mss15 and the Lineage comparison (2026-12-19, phone at a window): no signal in either system.** UniXNU searched 20 satellites for
  15 minutes and heard none. Then Lineage, same spot, through `experiments/modem/sats/run.sh` (counts and signal strength only):
  engine started, 23 listed, 0 heard in 240 s. So our start of the engine does what Android's does, and the signal is missing in
  both: the window (coated glass, the direction it faces) or the phone's own GPS antenna. Outdoors in Lineage tells them apart.
  The first outdoor try (`sats/outside.sh`) counted indoors: it ran out before the phone left. The script now waits for the cable.
- **The GPS bridge to iOS (2026-12-19).** gpsd and locationd expect Apple's own GPS chip, so this uses
  locationd's door for simulated locations: CLSimulationManager (CoreLocation), XPC service `com.apple.locationd.simulation`.
  `-[CLSimulationControllerAdapter listener:shouldAcceptNewConnection:]` (locationd 0x100C87D44) asks for one boolean entitlement of
  the same name. Kernel: `gpsParse` (Sdm845Slpi.cpp) keeps the latest good position report in sysctl `debug.s9gps`, readable by root
  only as it is the owner's location; `s9mss=8` keeps the modem link running (7 stops it at tick 60000). Helper:
  `package/s9tools/s9gps.m` (`-r` state without the place, `-t LAT,LON` a test place), in `out/gps-24B156`, trust `574d1ae9…` (pinned;
  the payload is built with it). Test entry `xnu-ios27-gps`. `experiments/modem/gps-parse-test.sh` checks the parser and the shared
  struct on the Mac. Also fixed: the log's uncertainty read TLV 0x13 (the ellipse's minor axis); it is 0x12.
  Limits: apps can see `isSimulatedBySoftware`, and the engine never rests, which costs battery.
- **gps1 (2026-12-19): the helper works; iOS's Location Services switch is off.** s9gps and `s9loc` (a receiver: asks as
  TimeZone.bundle, prints accuracy and distance only) are in `/private/var/s9dev/bin` on #30. The kernel side ran (root reads
  `debug.s9gps`, 18 satellites searched, 0 heard). locationd took 115 test places, refused none and logged "Sending through
  simulated location". Nothing came out: `s9loc` says Location Services off, authorization 2 (denied), and Maps showed no dot. The
  time zone stayed.
- **gps2 and gps3 (2026-12-19): iOS hands out the places s9gps gives it.** With the owner's yes, Location Services was switched on
  in Settings (`experiments/modem/loc-on.sh` drives the screen from the Mac; the switch took a short swipe, not `s9hid tap`). It
  stays on over a restart. Then `s9loc` got the made-up place within 2 s: 0 m off, good to 10 m, marked simulated. Before the feed
  there was no location. **Side effect:** iOS sets its time zone from the place. gps2 fed Paris and the phone went to Europe/Paris;
  gps3 fed New York and it went back to America/New_York. gps-ios.sh now feeds New York (TEST_PLACE= for another). Maps shows no
  dot: it has no location permission yet (its arrow asks) and no tiles offline. Right after boot some places arrived 12 s old.
  Not proved: a real fix from the modem, as no satellite has been heard. Next: the outdoor check in Lineage.
- **s9gps at boot: built 2026-12-19, not installed or run.** `s9devd` has a third child that keeps s9gps running when the kernel has
  `debug.s9gps` (s9mss=8) and `bin/s9gps` is there. s9gps now sends start with every fix, as a restarted locationd forgets it. Both
  are in `out/gps2-24B156`, trust `c5811e4a…` (pinned, and what the current payload is built with; the older tools stay trusted).
  **GPS is parked until the other work is done (the owner, 2026-12-19).** To install (a #30 write: ask): `experiments/modem/put-gps2.sh`, which tries the new s9devd beside the old one first, since the
  debug shell depends on it. Still open: letting the engine rest when nothing asks for a location.
- **Next (was):** QMI clients in the kernel: UIM card status and NAS serving system / signal strength (log states only; never
  log IMEI, IMSI, ICCID or the phone number), then LOC (service 16) for a GPS fix. Then the iOS side: CommCenter and
  locationd expect Apple's baseband and GPS, so each needs a bridge.
## Swipe up for home, and the interface scale (2026-12-24, cam22-cam24)

The owner: the interface looks the wrong size, and only the Power button leads anywhere; is there a swipe up for home?

- **Swipe up for home works:** `[adt.buttons.u32] home-button-type = 2` in `board.toml` (n104ap's own value; we never had it, so iOS took the phone for one with a
  Home button). cam23: up from the bottom edge unlocks and leaves an app; down from the top right opens Control Center. Not tried: up and hold (the app switcher), a
  real finger.
- **Testing it:** SpringBoard's edge gestures need the edge mark that `NativeHidInput.cpp` puts on touches from the driver. `s9hid swipe` events don't have it and never go
  home. New: `s9sysctl -w debug.s9touch=50995040` (x1 y1 x2 y2, two digits each, percent of the glass) sends a swipe through the touch driver. With 100000000 added
  it rests before lifting, but sends no samples meanwhile, so iOS still takes it for a flick.
- **Home screen, keyboard and status bar, done (cam27-cam29, 2026-12-24).** The owner: no Camera icon, the keyboard and the status bar look wrong, a 5 x 6 grid
  is wanted. All checked in cam29 by screenshot and simulated taps:
  - *Size:* 1320 x 2532 at 3x, 440 x 844 points, scaled to 1440 x 2762 by the DPU (`native_ufs_dpu_letterbox_default`, Sdm845UfsProbe.cpp). SpringBoardHome
    takes it for screen type 17.
  - *Camera's icon* needs MobileGestalt's "still-camera": `camera-rear` on `/arm-io/isp`, which Sdm845Camera.cpp publishes from stage 4. The old "no" was saved
    in the cache's CacheData (answer index at +0x3a of the question's entry: value at 8 * index, valid byte at 0x1680 + index), so the cache was removed again
    (`mgreset`, the owner's yes).
  - *Text fixups* (board.toml): the 5 x 6 grid, its row spacing, the dock's margin, the emoji key (UIScreen's points per inch were 0), and the status bar's design:
    SystemStatusUI and UIKit each have a table of nine pixel widths, and an unknown one gets a "Fallback" design without a clock.
  - *The kernel's fixup table held 32 entries;* with 38 the last six were dropped with one log line each (cam28). It holds 64 now (native-text-fixup.patch).
    After adding fixups: `grep 'text-fixups\[' out/logs/NAME.klog.txt` must be empty.
  - *How it was found:* debugserver attaches to SpringBoard, and lldb is too slow over it, but its protocol is easy: call a function on the stopped main thread
    (set x0..., pc, lr = a breakpoint) and read the result. `[UIWindow recursiveDescription]` named the Fallback class at once.
- **Front camera, works with the colour bars (cam30, cam31):** Camera opens on the rear lens, the switch button goes to the front one and back, no frames lost, and photos save
  (IMG_0003 and IMG_0007). It was black until cam29 because `_CMIOExtensionFigCaptureDeviceCreateInternal` (0x1b0e26768) takes a device's first stream only: `s9cam` now
  offers two devices with one stream each, and the source's ID and name go by its position (board.toml: `a0ebf0` and four at `a0ec20`; the one at `a0ea20` is gone).
  **Which way up:** iOS turns both pictures by the same quarter, but Samsung's device tree has the sensors at 90 (rear) and 270 (front), so s9raw.c reads the front one from the
  far corner (`turned`; cam12's s9cam, cam31). The bars came out reversed as they should; nobody has looked at a real face yet. Front photos are 980x552, because Camera zooms the
  front lens to 1.3x by default (the arrows button goes to 1x) and the stream is only 1280x720. Trust bundle: `out/cam12-24B156/owner-trust.bundle`.
- **The preview froze after 7-10 pictures (found in cam31, by the owner; the colour bars never move, so the tests missed it).** The log says it: `BWImageQueueSinkNode (Displayed
  Frames)` fps 0 and `BWPixelBufferPool` err -6689 on every frame. The preview's pool has 9 buffers; all came back to it in cameracaptured, but each surface still had a
  system-wide use count of 1 from backboardd: our Metal plugin counted a surface in use while a *texture* on it lived (`countUse`), and QuartzCore caches those. Now it counts
  while a command buffer that names the texture runs (`NBTexture purgeHold:`). **FIXED: GPU bundle 0070, on #30 since cam32**: about 20 pictures
  a second shown with both lenses, bars and real, over a minute (was 0 after ten). Trust `out/cam13-24B156/owner-trust.bundle`
  (gps2 -> gpu-0070 -> cam13, both pinned); `out/tools/next.sh` uses 0070's code ranges.
  Rollback: `G=out/gpu-24B156-0069/root experiments/gpu0041/put.sh` with 0069's trust and code ranges.
  Test with the counts, not the bars: `s9log` on cameracaptured, "Displayed Frames", must stay near 20 (the sensor gives 30; cameracaptured
  takes 2.6 cores and s9cam 16-19 ms a picture).
- **Open: picture quality** (owner: "terrible"). In the dark room both sensors sat at full exposure and gain with level 2-9 of a wanted 153. s9raw.c then has no digital gain, no
  noise reduction, and clips below black before the white-balance gains, which tints dark noise magenta.
  **On the phone since cam33 (cam14: `out/cam14-24B156`, pinned), 30-33 ms a picture there, 17-20 pictures a second shown. Its verdict from the owner: "quite blurry, grainy, and dark". On the phone since cam34 (cam16: `out/cam16-24B156`, pinned; cam15 was never installed), for all three: the main camera's aperture is pushed open to f/1.5 (`irisOpen`, chip 0x4c on the lens motor's bus and supplies, the pulses from Lineage's trace; it answers, whether it had been closed before isn't known), exposures up to 1/15 s (frame length 0x0340 grows, `S9CAM_SLOWEST`), brightening up to 8x towards 15 %, a search for focus in 24-51 frames instead of ~70 that looks near the last place first, noise averaging that follows the hand (`s9raw_moved`, up to 24 pixels a picture; the noise estimate limited to what the gains explain), and edges sharpened (`s9raw_sharpen`). Processor time a picture: read and measure 6 ms, convert 50, steady 13, sharpen 7, over four threads 31-33 ms; ~15 pictures a second in the dark. Still left for sharpness: the picture is only 1280x720, and the stabiliser (chip 0x24, `trace-i2c.txt`) is off, so its lens hangs loose.** s9raw.c reads each colour at the picture pixel's own place (before, a 2x2 block as it was, up to a raw
  pixel off: coloured, jagged edges at the rear mode's step of 1.575), keeps values below black, brightens up to 6x once the sensor is at its limit, takes white balance from
  16-cell averages, and averages still 8x8 blocks over time (`s9raw_steady`). On a made-up scene (`experiments/s9raw/`, paths are the scratchpad's): day 28.9 -> 30.5 dB,
  indoor 26.5 -> 29.3, dark 9.3 -> 26.4; no trails behind a moving block. Still missing: lens shading, sharpening.
- **Privacy:** Camera's corner button shows the last photo, so no screenshots of Camera once the owner has taken one, colour bars or not.
- **Open: the same USB drop again in cam31, at 753 s (cam29: 739 s).** cam26 ran 4486 s without one. Both runs had debugserver sessions over iproxy; not shown to be the cause.
- **Open: cam29 lost USB at 15:13:22, about 13 minutes after the start; iOS itself kept running.** The Mac still listed the USB device, but usbmuxd saw no phone. Replugging the
  cable 11 minutes later brought it back. The phone's log (`out/logs/cam29.after-drop.klog.txt`) shows nothing at that moment: no reset or suspend, and the mux counted
  0 read and 0 write errors when the cable came out. The "s9usb: t...s" status line stopped at 600 s, so the controller's state at the drop isn't known. Seen once. Sdm845Dwc3.cpp now
  goes on with a line a minute and one after 30 s without interrupts, with each endpoint's last command (built 2026-12-24 after cam31, not booted).
- The kernel's "text-fixup: ... applied" lines stop after the 16th, so a missing line means nothing: read the bytes in memory (debugserver on any process).
- **Scale, first step (cam24):** at 2x the screen was 720 x 1380 points, an iPad's width, so all was small (a big iPhone has about 440 x 956).
  `offline-legacy-unit-scale=3` in the entries `xnu-ios27-user`, `-cam` and `-cam-prof` gives 480 x 920. iOS kept 2x until MobileGestalt's cache on #30 was removed
  (approved 2026-12-24; its CacheData now holds 3.0 at 0xec8). `rm` as root gets EPERM: use the kernel's `mgreset` request (mg2, below). The old file is in
  `out/mg-cache-backup/`. Checked in cam24: home screen, Calculator (simulated taps land on the right keys), swipe up, Control Center, Camera with
  the colour bars; no panic, no new crash report. A fresh install has no such cache, so it should start at 3x (not tried).
- **Camera's top buttons (fixed, cam25):** at 3x the flash and Live Photo buttons were half off the top edge. CameraUI puts their bar (41 points high) 4 points
  below the top of the 16:9 picture (sub_1bf637ae4), and that picture starts at 920 - 853 - 93 = -26 points here. A `board.toml` text fixup makes the 4 a 30, so the bar goes
  to y 4..45, above the 4:3 picture (from y 71). Seen in cam25; the Live Photo button takes taps. In Video, 26 points of the 16:9 picture stay off the top; that is left.
- **The black strips** at the top and bottom don't cause this: they keep the picture clear of the round corners.
- **Apple Account:** Settings' sign-in still can't work (see "Apple Account" below). `https://www.icloud.com` opens in Safari with its Sign In button; signing in there not tried.

## Cameras: photos and videos (2026-12-24, cam25-cam26)

Tested with the sensor's colour bars only (`cam-bars`); a real scene is still unconfirmed.

- **The shutter aborted Camera** (cam25, twice): "settings.processedFileType must be present in self.availablePhotoFileTypes". AVGestalt says an iPhone 11 has an HEVC encoder, so
  Camera asked for HEIC; AVCapturePhotoOutput offers only JPEG for this camera. A `board.toml` fixup in `CAMCaptureCapabilities initWithHostProcess:` makes the answer no.
- **cam26:** the shutter saves a 1280 x 720 JPEG (orientation 6, right bars, thumbnail in Camera and Photos). A 12 s video records and saves: H.264, 1280 x 720, 333 frames
  (27 a second). No panic, no crash report.
- **Live Photos** work since cam92 (2026-12-31): see "Live Photos" further down.
- **Open:** white balance can't be set by Camera, photos are video-sized (the sensor
  mode is 1280 x 720). The log showed `CMPhotoUnifiedJPEGEncoder` -16994 on every preview frame: that was Live Photos failing
  to keep the last seconds (below). `BWPixelBufferPool` -6689: not looked into.
- Reading Camera's reason for an abort: `s9log` is a live stream, so start it first, then press: `s9log -t 40 -P 'process == "Camera"'`, and look for "Terminating app".

## Sound (2026-12-26: the speakers WORK, YouTube in Safari by the owner's ear with the volume buttons; ask right before anything plays)

- **Kernel, `s9adsp=5` (entry `xnu-ios27-sound`; `Sdm845Slpi.cpp` "Playback", `Sdm845Audio.cpp`):** a 64 KiB ring of 10 ms periods; at three waiting it opens the clock, port, session, routing and amplifiers, and 1.5 s after
  the last one it closes them. `debug.s9beep=N` plays N beeps, `debug.s9vol` is the amplifiers' level (0x34, at most 0x40), `debug.s9pcm` takes frames and tells the state. After 5 s of zeros it closes too.
- **`Sdm845AudioService.cpp`:** S9Audio, the IOKit service the plug-in opens. **A sandbox exception, approved by the owner on 2026-12-26:** `NativeSandboxGrantProcess = audiomxd` on this service alone; the client refuses every
  other process by name. audiomxd's sandbox had refused a device node (snd2); the node is gone.
- **iOS, `package/s9audio` (`scripts/build-audio-plugin-ios.py`, tested on the Mac by `host-test.c`):** an AudioServerPlugIn with the devices "Speaker" and "Hawking", which VirtualAudio wants (HakiOS's finding, MIT).
  In `/private/var/ngpu/hal` on #30; the kernel shows it beside Apple's plug-ins (`audioPlugInView`, Sdm845GpuProbe.cpp).
- **The host clock.** CoreAudio has Apple's 24 MHz built in; this board's timer is 19.2 MHz. With 4096-frame buffers (YouTube, a dark screen) it asked for a 62.5 ms real-time slice, `thread_policy_set` refused it, the I/O thread
  died and every later start timed out after 3 s; Safari then killed its GPU process ("stuck loading", snd3). 39 text fixups in board.toml set CoreAudio's and caulk's numbers right, among them two copies of the 50 ms limit that
  HakiOS's script doesn't look for (snd4 still failed without them). `s9-text-fixup-dense.patch` makes room: 105 entries, 98 used.
  122 more places in AVFAudio, AudioToolbox, CoreMIDI and others are unchanged: times that apps convert there are 25 % long. Expect trouble in apps that schedule sound; not seen yet.
- **Measured (snd5):** 15170 and 2799 periods played with 0 errors and 0 frames dropped; lock sounds 3 of 3.
- **The motor, `Sdm845Motor.cpp` (on with `s9adsp=5`; `s9motor=0` off, `2` dry): WORKS (hap2/hap3, by the owner's hand: the kernel's own buzzes, then iOS's icon menus and keyboard).** A linear resonant one (LINEAR_1040):
  the clock controller's GP1 (0x164000, 19.2 MHz / 16 x 2/104) on TLMM 57 gives 23.1 kHz, the MAX77705's motor stage (0x66: MAINCTRL1 bit 7, MCONFIG bits 7, 6, 1) divides it by 128 to 180 Hz and takes the duty cycle as
  the drive (50 % none), PM8998 GPIO 18 switches its supply. Values from Samsung's ss_vibrator.c and star2qlte_motor_tuning.dtsi, and GP1 still held Android's when we came up.
  Held to 62 % (no overdrive), 1 s a run, then 0.5 s of rest. `debug.s9buzz=MS` (at most 300) buzzes without iOS. The battery's and the motor's threads share the bit-banged bus under a lock (`gBus`).
- **Haptics in iOS:** `[adt.product.haptics.u32] closed-loop = 1` in board.toml (MobileGestalt; an older Data volume needs mgreset once, done here by the owner's yes), a service of class AHSFirmwareReadyNotifier, and the
  plug-in's third device "Actuator" (method 1 of S9Audio). Each 256 frames become one strength; iOS's taps are 5 ms at 35-48 %. With it the charger's chime (1106) ends by itself; before, it played silence for good.
- **Once in 19 runs the motor "could not be switched on"** and then did (hap3); the next kernel logs which step.
- **Standby (hap3, `debug.s9chg=3`, 10 min dark):** 147-160 mA against 135-150 without sound.
- **In the everyday entries since mic1 (2026-12-26, the owner's yes):** `xnu-ios27-user` and `xnu-ios27-cam` carry `s9adsp=5` in place of `s9cputop=5` (a log line only; the 1024-byte cap). mic1 booted `xnu-ios27-cam`:
  motor ready, the start's sound 384 periods without an error, no panic. `xnu-ios27-user` itself hasn't been booted with it.
- **The microphone: plan (step 2 begun: `codecRead` in Sdm845Slpi.cpp works: mic1 read the chip id, 1 0 8 1, a WCD9340 v1.1, at 0xcf; steps 2-4 written 2026-12-26 as `micStep`. **mic2 (user's yes): every step answered 0 on the first run**, 119 buffers in 2 s, 0 errors, and the codec's part read back as off; but
  loudest 4, mean 0, 54 % not zero. A usual digital microphone (-26 dBFS at 94 dB SPL, assumed) gives about that in a quiet room and ~300 for speech close by, so it is either a quiet room or a dead
  input. **It hears: the same 2 s with three of our own beeps (1 kHz, 400 ms on, 200 ms off, -12 dBFS) gave loudest 44, mean 13, 75 % not zero**, with playback and recording at once. Not yet shown that
  this is sound in air and not coupling inside the phone (speech will tell), and it is quiet: expect to need gain (decimator 7's volume, 0x0aa4, 1 dB steps). Step 5, iOS, is next. How to run it: `debug.s9mic=1..5` records that many seconds, logs loudest, mean and the share of non-zero samples
  ("s9mic:"), wipes every buffer and switches the codec's part off again, checking that it reads back off; needs the owner's yes before each run; a test records the room, so ask first and keep only numbers: peak, mean, non-zero samples).** All mics are digital, on the WCD9340. Lineage's `main-mic`
  (linux-s9plus/out/audio/mixer_paths_tavil_cornell.xml): DMIC0 (MIC BIAS1, 1.8 V; DMIC clock 2.4 MHz, MCLK 9.6 MHz) -> DEC7 -> SLIMbus TX7 -> the ADSP's SLIMBUS_0_TX, one channel.
  1. There already (tone5-tone11): the ADSP powers SLIMbus, our NGD talks in register mode, the codec has its clock and reset and is on the bus at 0xcf, its interface at 0xce.
  2. Codec registers over SLIMbus value-element messages (mainline drivers/mfd/wcd934x.c, paged regmap): read the chip id first, which changes nothing; then the bring-up, MIC BIAS1, DMIC0's clock, DEC7.
  3. The codec's TX port 7 in the interface device, and the channel for it defined to the ADSP (NGD user messages: define channel, connect source).
  4. AFE port 0x4001 (SLIMBUS_0_TX) at 48 kHz, 16-bit, one channel; ADM open for capture; ASM open for reading; buffers through the same SMMU stream as playback.
  5. S9Audio: method 2 reads frames. The plug-in's fourth device "Codec" with one input and the data source `imic`, which VirtualAudio makes the built-in microphone of (HakiOS, docs/ios27/AUDIO-ROUTES.md).
  6. iOS's own microphone permission stays in front of every app; the mic's path must be closed whenever no app records.
- **Step 5, iOS's side, written 2026-12-26, on the phone since run mic3 by the owner's yes ("Yes, add the microphone")**; boots cleanly, the plug-in is loaded. **Whether iOS records is not known: the owner tries Voice Memos on
  2026-12-27.** If there is no microphone, look for "no builtin mic on codec" in audiomxd's log; "s9mic: on for iOS" in the kernel's says it was asked. Kernel: S9Audio method 2 gives samples (never waits), 3 listens or
  stops; the microphone goes off when told, when the client closes, or by itself after half a second without a read; gain 20 dB in the decimator (`debug.s9micgain`, 0-40). The codec's switch-on is spread over
  ticks so playback isn't starved. Plug-in: device "Codec", source control `imic`; `host-test.c` passes. Build: `out/audio-24B156-mic` (trust bundle 4e0dc668, its own code ranges);
  to run: put.sh with G=out/audio-24B156-mic/root, then next.sh with TRUST= and CODE_RANGES= pointing there. The earlier plug-in in out/audio-24B156 fits the same kernel.
- **2026-12-27, mic3: Voice Memos fails and closes its recorder** (the owner, twice); the kernel was never asked. VirtualAudio throws "could not get input device"
  (`RoutingHandler_PlaybackAndRecord_GenericConfig1.cpp:207`, at 0x101010-0x1010b4 of 24B156's `/Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin`): if the input device's UID is "Codec" it takes at most two
  sub-ports (constant 2 at +0x35c of Device_Codec_Aspen), and more were picked: probably the iPhone 11's four ('imic', 'smic', 'fmic', 'lmic'), which it sets on our device at its start. Newer iPhones have theirs on a
  device "Digital Mic" (Device_DigitalMic_Aspen), which makes the same port without conditions and is not held to that limit. The plug-in's fourth device is now "Digital Mic", and its source control takes a list with 'imic' in it
  (it answered `!siz` to four). Built as out/audio-24B156-mic2 (bundle 54771b33…). **On the phone in run mic4: Voice Memos records and plays back (the owner, 2026-12-27)**: 4.18 s, 0 errors, loudest 450 at 20 dB, off again by itself. iOS has no `MicrophoneCount` here either
  (MobileGestalt, missing from the cache file); not needed for this check.
- **Each recording started 2 s late in mic4:** VirtualAudio sets the four sources and waits for the property to change (HALPropertySynchronizer.h:360, "timed out waiting for property data to be set"); the plug-in always answered 'imic'.
  Now it gives back what was picked and sends the change (out/audio-24B156-mic3, bundle e424d67c…). **Run mic5: that wait is gone, but a second one of 2 s came to light** (the owner: "Something's off"): when the
  number of picked sources changes, VirtualAudio waits for the input stream's channels to equal it (HALPropertySynchronizer.h:360, `sfmt` on the stream), and ours has one. It skips both waits if the pick is already
  what it wants (0xcd878-0xcd8a8), so the plug-in now starts with iOS's four picked. Built as out/audio-24B156-mic4 (bundle bd24bbae…); **run mic6: recording starts at once** (the owner, "Both work"; no time-out in the log).
- **Videos had no sound (mic5: Camera never asked for a microphone); fixed in mic6.** cameracaptured makes its audio source from the list of sources, and CMCapture adds the microphone to that list only from a model's
  AVCaptureSession.plist, which it reads only once it has found a built-in camera. Ours come from s9cam (CMIOExtension), and the plist for those has no microphone, so AVFoundation has no audio device. Five fixups in
  board.toml (103 of 105 used) read N104's list without a camera and take only the microphone from it. **Run mic6: the microphone is in the list** (`CaptureSourceInfo` in com.apple.cameracapture.volatile.plist, one source, DeviceModel N104); **and a video plays back with sound** (the owner, 2026-12-27): 13 s, 666 buffers, 0 errors, off again by itself. To check: "s9mic: on for iOS" in the kernel's log while Camera records.
- **Dictation: no key on the keyboard and no switch in Settings (the owner, 2026-12-27).** Settings shows its row only with MobileGestalt's "dictation" (Preferences_base.plist, requiredCapabilities), which is `dictation` in the
  device tree's `/product` (0x1b07d52ec); OfflineDictationCapability is `offline-dictation` there. Both were in board.toml for **run dict1 (2026-12-27, MobileGestalt's cache reset by the owner's yes): the switch and
  the key are there, and exactly those two answers changed, but no words appear** (the owner). assistantd: `deviceSupportsOnDeviceDictation: 0`, and Apple's servers need a device identity this phone doesn't have (`ADDeviceAuthenticationSessionV1`,
  "Could not initialize hardware info: -42600"; not to be forged). The microphone was never opened. On-device dictation asks MobileGestalt's HasAppleNeuralEngine, and without it no language file is downloaded either ("Installed" is
  No for every language); iOS's speech code has a path without one ("Skipping model compilation as this device does not support ANE"). **Run dict2:** a fixup answers yes in
  AssistantServices only (dyld_shared_cache_arm64e.07, 1324194, 60000034 -> 1f2003d5). The US English model was on the phone by then (com.apple.siri.asr.assistant.en_US, 657 MB, downloaded in dict1), but it is a cryptex, a disk image Apple signs for
  each device (`__RequiresPersonalization`), and mobileassetd can't get that signature: `SecureUnableToPersonalize(6535)`, "Permission denied"; ConcertsRanking's model, sealed the same way, has the same error. So it is never installed. **Closed: not
  supported.** Opening the image without Apple's signature, or asking for one with a made-up device identity, is not something this port does. All three changes are out of board.toml again.
- **Headphones: skipped (the owner has no wired pair to test with, 2026-12-27); the plan, nothing written.** The jack is on the WCD9340 too, so it is the microphone's path the other way round.
  1. iOS: a new device "Codec" with a stereo output and `'jack'` (0 or 1) in its **output** scope makes the wired headphones' port (AUDIO-ROUTES.md). The microphone keeps its own device, "Digital Mic", so a
     "Codec" without input sources is right. No `'jack'` in the input scope: a headset microphone's port with nothing behind it would swallow recordings.
  2. Jack: Samsung's device tree has `qcom,msm-mbhc-hphl-swh` and `gnd-swh` = 1 (sound-tavil), the settings for the codec's own plug detection (MBHC). Read its state first, on change only, with three equal reads before it counts.
  3. Sound: AFE port SLIMBUS_x_RX to the codec's RX ports, mixers INT1/INT2 to HPHL/HPHR. Samsung's "headset" path (mixer_paths_tavil_cornell.xml) names the controls and volumes to stay at or under.
     On plugging in: speakers muted first, then the headphones on. Pulled out: headphones off first, and nothing left of the song goes to the speakers.
  4. Volume: start well under Samsung's level with a hard cap, first test with the headphones **not in the ears**, and ask the owner before it.
  Needs the owner's own wired headphones. The register steps have to come from Linux's wcd934x.c, wcd-clsh-v2.c and wcd-mbhc-v2.c (the copies in the scratchpad went with the Mac's restart).
- **Open:** the other microphones, headphones, the earpiece alone, the drift between the ADSP's clock and the CPU's (long songs), the 122 other clock places, Bluetooth sound.
- Payload: `out/tools/next.sh` takes `out/audio-24B156`'s trust bundle and code ranges by default now. New kernel globals don't fit `__DATA`: allocate.

## Late Swift timers, a quieter home screen, Control Centre (2026-12-26, tb1-cc3; from the Exynos S9+ port)

Taken from danstronics/ios27-s9plus-exynos and Scion-Project/scion-kernel (the same iOS build), checked and measured here. All of it is on; nothing is written to iOS itself.

- **Swift's waits ended late: FIXED** (three `board.toml` fixups). iOS's libswift_Concurrency turns nanoseconds into ticks with Apple's 24 MHz as a constant; this counter runs at 19.2 MHz. A 1 s
  `Task.sleep` would have ended after 151 s at 10 minutes of uptime, 15 minutes at 1 hour, 6 hours at 1 day. Now 1.000000 s at each (`experiments/timebase/swift-sleep.sh`, which steps the
  live conversion code before and after; no app's timer was timed). The audio frameworks have the same constant in 298 places: not done, with the sound work.
- **Home screen (home1, five fixups):** a still home screen draws 1.1 frames a second instead of 10.0, and all programs together take 15 % of one core instead of 39 % (backboardd 15.5 → 1.3; the "before" has
  some one-off background work in it). Page swipes: no clear change. Their
  "longest gaps" of 650-815 ms in `home.sh` are not stalls: they start about 0.7 s after the finger lands, when the page has arrived (`swipe-rest.sh`: the panel then and 2 s later differ by 0.02 % at most, the Clock icon). While
  the page moves, frames come 17-50 ms apart, now and then 66 (`swipe.sh`, cc3). The Clock icon's hand now ticks once a second.
- **The Stocks widget took a whole core until iOS killed it, 3-4 times after every start: FIXED** with two fixups of our own. The Exynos port's one covers views described item by item; Stocks goes through the same SwiftUI
  function's other way in. cc1, cc2, cc3: one start each, no kill. The price: VoiceOver doesn't read what is inside widgets. FindMyWidgetItem is still killed once per start, as before (tb1).
- **Control Centre opens about a quarter sooner** (`UniXNU/drivers/AdrenoMetal/ControlCenterKeep.mm`, in the GPU plugin because that is the one piece of ours SpringBoard loads). It keeps the two status bars between
  openings, makes the window key 1.2 s later, and lays each module out once 40 s after SpringBoard's start. Pull to first frame, on and off by turns in one start (`experiments/scroll/cc-ab.sh`, medians without the first pull of
  each block): cc2 349, 328 ms on, 421, 424 off; cc3 325, 355 on, 437, 447 off. Pictures on and off look the same. The first pull after a start: 497, 598, 577 ms with it, 851, 876 without (single pulls, different starts;
  which of the three parts does it wasn't looked at). Off while `/private/var/s9dev/run/cc.off` exists. In landscape (nothing is reused there) it comes up complete, also
  after an upright opening and back (`experiments/scroll/cc-side.sh`, made-up tilt over Calculator, one side only, not timed). Not tried: with VoiceOver.
  - **Left out: keeping the buttons' glass**, the Exynos port's biggest part (about 205 ms). Here Control Centre came up without its tiles from the second or third pull on (cc1, cc2), however it had been closed: iOS takes the glass
    down at every closing, and the work left out is what brings it back. The timings alone looked great; it was the picture that showed it.
  - A pull at the same spot while Control Centre is open goes to its next pages, and the third names the Wi-Fi network: close it first, and don't keep pictures of that page.
- **#30 holds GPU bundle 0073** (`out/gpu-24B156-0073`, trust `cd68796a…`, pinned; it extends the clean install's). Payloads built with the older trust refuse it, so `out/tools/next.sh` now defaults to 0073's trust and code ranges. Back:
  `G=out/clean-24B156/root experiments/gpu0041/put.sh`, then `TRUST=` and `CODE_RANGES=` of `out/clean-24B156`.
- `text_fixups`: 59 of 64 entries used. `experiments/timebase/fixups.sh` checks those of the shared cache in the phone's memory: 48 of 48 in place (cc3).

## Wi-Fi on the clean install, dropped sends, and dark mode (2026-12-26, torn1-wtx1)

- **Wi-Fi joined from Settings on the clean install** by the owner (WPA2; one wrong password first), and rejoined by itself after a restart; no link loss.
- **A quarter of the outgoing frames were dropped during big downloads: FIXED** (`Sdm845Wifi.cpp`, run wtx1). 64 send buffers, freed only by the station's loop, which sleeps 4 ms or sits in a chip command. Now 256, and the
  sender reaps the chip's completions itself when it finds none free. Before: 26593 dropped, 68487 sent; after: 0 dropped, 22418 sent.
- **Dark mode did nothing: a side effect of `dictation-status.sh fix`.** It replaces cfprefsd, and SpringBoard hears of settings by key-value observing through it, so the saved choice never reached it. After a restart
  Light/Dark switches at once. The script now says to restart the phone. New images carry the record and need neither.
- **The strip under the keyboard is iOS's own** (about 80 points, as on every iPhone without a home button; it goes with the swipe-up gesture). An ordinary field has the emoji key there, a password field nothing.
- `s9open -u prefs:root=...` often leaves Settings on its first page: check the title strip alone before tapping or keeping a picture (one tap opened the Wi-Fi page, names and all).

## The keyboard crawls with no network on a clean install (2026-12-26, torn1; the owner met it typing the Wi-Fi password)

- **Seen:** any text field open and no network: the app's main thread at 100 %, about 108 dictation checks a second, taps hardly answered. GPU, heat and memory fine.
- **Cause (24B156 disassembly and the log):** offline, `-[AFDictationConnection forcedOfflineDictationIsAvailableForLanguage:synchronous:]` (0x199836488) fills its cache at +0x20 from the preference "Offline Dictation Status"
  (com.apple.assistant.support) and tells its delegate that availability changed. The clean install has no such record, so the cache stays nil and every check tells the delegate again; the
  keyboard's dock updates on each (`updateDockItemsVisibility`) and checks again. With a network this path isn't taken.
- **Fix:** an empty record. In `install/make-p30.sh` for new images (one built and mounted 2026-12-26: the record is in it; not booted); `experiments/keyboard/dictation-status.sh fix` for a phone that is installed already (**a write to #30: ask**). **Run on this phone 2026-12-26 with the owner's yes, and it works:** 9 checks when the
  keyboard opens, then none, still without a network; the keys and the first-use tip answer at once.
- The blank strip under the password keyboard is probably iOS's own: the emoji and microphone keys sit there and a password field hides both.
- A debugserver attach stops the app: held for more than 10 s, iOS's watchdog closes it (Settings, 13:36:58). Use `s9log` first.
- `debug.s9touch` is a percentage of the glass; the picture starts 100 px down and is 2760 px high: y % = (100 + 2760 * y / 2532) / 29.6 for y in iOS pixels.

## The published repository, built from scratch on the Mac (2027-01-01; nothing written to the phone)

`fc3f9e6` with `get-unixnu.sh`, INSTALL.md sections 1, 4 and 5.1, in `out/pubtest` (deleted afterwards), about 25 minutes. The network was blocked (a dead proxy) and GitHub's repositories, GNU's archives, Apple's headers and the kernelcache came from
copies here, so nothing was downloaded; each source was asked for by commit or HEAD request and is still online.
- **Same as the phone's:** UniXNU's tree, the 18 tools (s9cam with Live Photos too), the sound plug-in, all 89,702 kernel symbols (paths and date differ). The GPU plug-in differs in paths and size from bundle 0073, not looked into further. `make-p30.sh` made an image with this s9cam and `cam-zoom`.
- **Faults in the guide, fixed:** U-Boot's patches were never found (`git -C u-boot apply ../uboot-s9plus/patches/*.patch`: the shell expands the `*` from the folder above, where that path doesn't exist); copying `fileset-reference` a second
  time failed on read-only headers (`cp -Rf` now); the mount check looked for a folder only this Mac has; the table said automatic brightness wasn't there.
- **U-Boot, the same day:** the published copy's patches and `uboot-s9plus/build.sh` give November's image (`uboot-s9plus/out`, 2 November) except for five bytes of the build time, once `git describe` and `SOURCE_DATE_EPOCH` are made equal
  (a full clone's version text is six letters longer, which moves addresses). It needs GNU make 4 and coreutils (Apple's make stops at `undefine`, Apple's `cp` at `-T`); gnutls only for the host tool mkeficapsule. This Mac has Homebrew's make
  again; coreutils was a temporary build and mkeficapsule was switched off for the test.
- **UEFI, the same day, on the Linux PC:** the guide named no Mu-Silicium version and a file `build.sh` never makes (`-debug-dsdt`); both fixed. Mu-Silicium `7a2ada19` (28 October, the version the old tree had) and its submodules are online, 5.7 GB;
  the DEBUG build takes 15 s there. `iasl` was missing: Mu's own pinned `edk2-acpica-iasl` package stood in. The result (`uefi-s9plus/out/Mu-star2qlte-debug-guide0101.img`) has the 98 modules of the image the phone uses (`-debug-dsdt`, 29 October) plus
  `CpuPerfDxe`, a new `RtLogDxe` and larger ACPI tables, all of it for Windows (commits 0a7ac4a to 380b021). Nearly all other modules have the same size and differ in some hundred to thousand bytes, probably the compiler's version.
- **iOS starts from that UEFI** (cam93, `IMG=out/Mu-star2qlte-debug-guide0101.img`, one-shot, the phone's installed one untouched). Against cam92: all eight cores up, same clock steps, peak 80.8 °C (80.4), 0 panics, 0 GPU recoveries, touch, charging, Camera
  opened three times at 30/s. Watched for about 10 minutes. `CpuPerfDxe`'s visit to CPU 4 doesn't disturb UniXNU's start of the cores. If it ever does: build with `DROP=CpuPerfDxe`. `iconservicesagent`'s EXC_GUARD reports are older than this (12 on 31 December).
- **Not done:** the whole guide on an erased phone; UEFI installed through `install.sh` and not loaded once.

## The install guide, followed from a fresh clone onto an erased phone (2026-12-26, fresh4-fresh7; the owner's yes)

**It works.** Clone of `0ab295a` / UniXNU `6a5d8f1` in `a fresh clone`; INSTALL.md sections 4 to 6 and 9 as written; #30 replaced by the clone's image. First start: iOS up, 49 of
50 staged apps (not the Vision Pro one), no Setup screens, no panic; six apps opened; Camera and its stabiliser with the bars; Safari's helpers start. The tools came out byte for byte as the phone's.
Not done again: the 11 GB from Apple, the boot chain and the carve (sections 2 and 3). Wi-Fi joined later the same day. Not checked on it: a Bluetooth mouse (the owner set it aside, 2026-12-26), a real photo, audio (these need a person).

- **Three faults the usual folder had hidden, fixed (not committed yet):**
  - `dev-ssh.sh`, `timed-run.sh` and two experiments looked for the shell's key in `out/devroot`; the guide builds it in `out/devroot-24B156`. Now that one first, then the old one.
  - `--reboot ENTRY` booted `xnu-ios27-daily-gov`: S9Log.c read 64 KB of a menu that is 165 KB now, so the later entries were lost. Now 512 KB, and an edited menu without its default is not written.
    (1 MB failed too: AsciiSPrint writes nothing into a buffer over 1,000,000 bytes.)
  - `install/p30-put.sh` stopped without a word when the image had no `.sha256` beside it. It also writes #31 now (`PART=31`), and writes nothing if the bytes are already there.
- `make-p30.sh` without sudo is the way that has been booted; the guide says so now.
- **The iOS from before the test** is in `another folder/unixnu-s9plus/out/p30-backup/p30-before.img` (sha256 bb115d04e119…, the owner's photos and Wi-Fi password are in it: private, never in git).
  It goes back with `install/p30-put.sh write`.
- **The phone's debug key is the clone's now**, copied to `out/devroot-24B156/ssh` here; the old iOS has the one in `out/devroot/ssh`.
- **The owner keeps the clean iOS (2026-12-26).** This folder's builds fit it now: its trust list, code ranges and GPU plugin are in `out/clean-24B156` (pinned in `profile.toml`), and `out/tools/next.sh` uses them by
  default. Checked: kernel, payload and card files from here start it (run torn1). For the old iOS: `TRUST=../unixnu-s9plus/out/cam18-24B156/owner-trust.bundle` and `CODE_RANGES=` the gpu-24B156-0070 one.
- **A jump to 0 out of `objc_msgSend`: FIXED in the kernel, `s9-objc-torn-hit.patch` (2026-12-26, on by default, `s9objc=0` = off).** SpringBoard died of it in fresh6, 20 s after its start. libobjc writes a method
  cache entry {method, selector} with one `stp` (0x180408824) and `objc_msgSend` (0x188000800 in 24B156, not in libobjc's own text) reads it with one `ldp`; Apple's cores do that in one piece (FEAT_LSE2), the
  A75-class Kryo doesn't promise it. The crash's registers were slot 3 of a new 4-entry cache with the selector in and the method still 0. Now `handle_user_abort` reads the entry again and goes on at the method; any
  other jump to 0 crashes as before.
  - `experiments/objc-torn/torn.sh` sets those registers in a tool of ours through debugserver (writes nothing to #30): without the patch the whole entry crashes at 0, with it the tool exits 0; a wrong selector and
    an empty entry still crash.
  - **Not seen in the wild yet:** `s9sysctl kern.s9_pac.objc_torn` counts the hits it finished (`objc_torn_lost` the ones it gave up on, wrong selectors included). A number above 0 on a phone where torn.sh hasn't run
    since the start is the proof that it was a real cause.

**Again with the sound steps (2026-12-27, fresh8; the owner's yes):** the phone's iOS was saved to `out/p30-backup/p30-before-2026-12-27.img` (git-ignored; it holds the owner's data: never share, ask before deleting) and #30 written
with an image from `install/make-p30.sh` (main folder's builds: plug-in mic4, GPU bundle 0073). First start: 49 apps, S9Audio opened by audiomxd although its files belong to `mobile` here (`root` on the old #30, where they were copied by hand),
no MobileGestalt reset needed. **The owner: sound, vibration and recording all work.** Log: recordings of 1160 and 234 buffers, 0 errors; playback 0 errors. ScreenTimeAgent aborted once during the first start, as on earlier fresh installs.

## Front camera: its focus motor (2026-12-27, on the phone since cam50)

- **The owner's verdict on cam50: "still bad".** 130 frames in 8 s: 1/15 s at full gain, hand-held. On the phone since cam51: `out/cam20-24B156` (pinned), all of it for the front camera only, no verdict yet
  (`experiments/s9raw/selfie.py`: a made-up selfie, old against new, in three lights; the rear camera's scores are the same as before):
  - *Dark corners:* the lens gives the full sensor's corners about a quarter of the middle's light, by the shading table in Samsung's `imx320tuned.bin` (`lsc34`). `s9raw_convert_rows` makes up for it (`shade`: all of it
    up to 4x gain, half at 16x). The rear one has much the same falloff (3.4x in `imx345tuned.bin`) and is NOT corrected yet.
  - *Colours:* a matrix of its own, near Samsung's for lamps (`cc13`). Bright skin fades to white, not yellow. White balance keeps to the kinds of light there are, as a face isn't grey. Samsung's file has no white-balance data.
  - *Smear:* at most 1/24 s (was 1/15 s), as nothing steadies this lens. *Grain:* `s9raw_smooth`, within a picture, only when there is noise (about 0.8 ms a picture on the Mac, where converting takes 4).
  - *Focus:* searches 220 to 436 (was 172 to 460), so it is done sooner.
  - *In cam51 (numbers only, dim room):* 933 frames, none lost, 24 a second; focus at 278 after 3 s; white balance 1.61/2.15. But 117 ms of processor a picture (convert 79, smooth and sharpen 21), some 2.8 cores.
  - **The owner on cam51: "still bad".** Their photo: a dim room again (level 47 of 959 at full gain and 1/24 s, brightened 3 times, noise 5.2), and 1.67 MB for 1920x1080, which points to grain. Not opened. Checked and
    not the cause: both sensors have the same colour order in the vendor's files. Under-screen isn't it either: this camera has its own window above the screen.
- **THE CAUSE (2026-12-27, from the owner's two selfies, opened with their yes and deleted): half of the front sensor's pixels were almost black.** A fine grid lay over the pictures, at 0.3125 and 0.344 of the picture's
  pixels: a pattern every 2 and 4 sensor pixels. The vendor's mode for this sensor is an HDR one (0x0220 = 0x61, "ZZHDR"): half the pixels, in zigzags, take their exposure from 0x0224, not 0x0202. Lineage always writes both
  alike; we left 0x0224 at the list's 161 lines, a twentieth of the other. `experiments/s9raw/selfie.py DIR 1 short` makes the same grid. The colour bars can't show it, nor could any number we logged.
  - *Fix:* `twoExposures`, `expose()` in `Sdm845Camera.cpp`. The rear sensor's mode has 0x0220 = 0.
  - *Also from the pictures:* the face dark under a bright lamp, so the front camera now meters 70 % by the middle (`look.middle`); strong smear, some of it surely from the grid being taken for noise (`s9raw_steady`).
  - **On the phone since cam52: this kernel and `out/cam22-24B156` (pinned; cam21 with this metering). The owner's verdict: "Much better" (2026-12-27).** Numbers from 26 to 86 pictures in the owner's hand: level 102 at 1/30 s and gain 10.9, no
    brightening (cam51: 47 at 1/24 s and gain 16, brightened 3 times; the room's light may differ); focus at 339, 2.1 times the lowest contrast. cam21/22 do the same picture as cam20 for less: front converting 3.6 ms on the Mac (cam20 4.2, before all this 3.1),
    the rear one's back to what it was (cam20 had made it 15 % slower). **Heat (cam52, 4.3 minutes of
    front camera, dim room, 24 pictures a second):** battery 34.8 -> 39.0 C, flattening; cam20 went 34.1 -> 38.8 in the same time and 40.0 after six minutes. So the cheaper converting hardly shows: 105 ms of
    processor a picture (was 117), some 2.4 cores, and iOS's own part grows with the 24 pictures a second (the rear one makes 15 in the dark). No crash, no frame lost. **On the phone since cam53: this
    kernel and `out/cam23-24B156` (pinned):** 20 pictures a second in dim light with the same 1/24 s (`expose()`), and the brightness smoothed once, not twice, below noise 4 (`TWICE`). **No cooler:** 35.0 -> 39.3 C in the
    same time, though it made a sixth fewer pictures (none lost). The cores stand at the camera limit's clocks all the time (1324 and 1364 MHz, the drawing boost never ends while the preview draws), and the GPU at
    520 MHz. What the 20 a second does give is room for a lower limit: 38 ms a picture of the 50 there are (`debug.s9camlimit`, now 14144).
  - **PANIC in cam53 (17:44, 2026-12-27), set off by trying `debug.s9camlimit=12123` (see the next point), but a bug of its own.** Data abort at far 0x290 in `NativeAdrenoUserClient::dispatch`
    (`UniXNU/drivers/Adreno740/NativeAdrenoUserClient.cpp`): a GPU map refused with 0xe00002d8 (not ready) because the connection was already closed, and the counters for refused maps then read through `vm_`, null
    after `close()`. So any app that leaves while it maps GPU memory could restart the phone. *Fix:* `else if(vm_)`. On the phone since cam54.
  - **Never set the limit's last digit (the GPU's level) below 4 on a kernel older than 2026-12-27 18:30: the GPU hangs.** The governor's boost for a waiting app went to level 4 whatever the camera's limit, the
    governor back to 3: 264 clock changes in 10 s (cam54; none in the four-minute runs), then a hung job (RBBM hang detect, 0x800000), and backboardd or cameracaptured aborts on the lost device: the home screen
    restarts. Twice in two tries. That the changes hang the GPU is an inference. *Fix:* the boost keeps to the limit (`Sdm845GpuProbe.cpp`), on the phone since cam55: with 12123, both cameras opened and switched for 90 s, some 10 clock changes and no hang. Level 3 is too slow for the preview anyway: 99.9 % busy.
  - **`s9camlimit=12124` (cam54, CPU clocks 1132 and 1057 MHz, GPU as before): 33.3 -> 37.3 C in the same four minutes,** 20.2 pictures a second, none lost, 42 ms a picture of 50, hottest core sensor 57 C on average (62). It
    started 1.5 C cooler than the others, so the 4.0 C against 4.2 and 4.3 proves little. **Left at 14144:** the gain is small and the rear camera, up to 24 pictures a second, needs the speed. Closed here: a real gain needs the
    converting off the CPU (the ISP, or a GPU shader).
  - *Reading a panic of this kernel:* native address = printed address - (Kernel text exec base - 0xfffffff00730c000), then `atos` with the dSYM in `out/star2qlte/.../tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837`.
  - *Lesson:* compare every register Android writes for an exposure, not only the ones the rear sensor needs; and ask for a picture early.
- **Checked in cam50, by numbers only:** the motor answers, the search ended at 290 with 1.8 times the lowest contrast; 527 frames, none lost; 64 ms of processor a picture for converting (rear 48), 15 pictures a second in
  that dim room (1/15 s, full gain). **Not judged by the owner yet**, nor has the 1x start been looked at.
- For tests with the phone lying on its side: `debug.s9tilt=1` before Camera opens, or it turns, taps miss and `s9hid menu` doesn't close it (cam50). Set it back to 0. `s9hid power` always stops the camera.
- Samsung's tuning for the sensors is in `/vendor/lib*/camera/imx320tuned.bin` and `imx345tuned.bin` (copies in `out/cam`, never in git): read with the index at 0xa4 (as `sensormodule.py` does): black level 64 to 65.5, colours, lens shading.

- **Likely why it was "quite bad": out of focus.** These notes said it had no focus motor. It has: AK7372 at 0x0c on TLMM 93/94 (Lineage's i2c@89c000), supply S2MPB02 LDO16 2.8 V (register 0x2d), which
  Lineage switches on right after the sensor's reset (`out/cam/trace-i2c-front.txt`, `camdbg.txt`; the vendor's sensor module names it too). `00 00`, `00 90`, `02 00` wake it; Lineage's positions were 269, 294, 320.
- **Driver:** `Motor`, `kFrontLens` in `Sdm845Camera.cpp`. s9cam searched 172 to 460 in cam50 (`s9raw_refocus`, `front`), a guess around Lineage's positions; look at `focus at` in its log.
- **Preview:** 2640 -> 1280 read two samples in each direction, so many pixels did nothing. Now four (`tent`): +0.7 to +1.4 dB on made-up scenes, detail 0.91-0.94 (was 0.97-1.01), 3.7 ms a picture (was 3.2, Mac).
  Photos use the cubic there too. The rear camera's scores are the same. Test: `experiments/s9raw/sharp.py DIR front`.
- **No 1.3x zoom at the start:** CameraUI fixup in `board.toml` (105 of 105 used with the next one: a new one needs room first).
- **The rear camera opened at 2x, always (found 2026-12-27, the owner's remark).** AVGestalt says yes to an ultra-wide rear lens, whatever `unique-model` says, so Camera took ours for the wide half of a pair: device 6, zoom 2.0,
  the picture cut to half in each direction. Every rear photo's sharpness was judged at that crop. *Seen* with the colour bars (`cam-bars`) and numbers from the screen: a bar 293 pixels high, and 146 (1x) in the same app after its
  two flags (`isBackSuperWideSupported` at +0x99, wide dual at +0xa0) were set to 0 through debugserver; the 2x button was gone too. *Fix:* fixup 0x72029fc in `board.toml`, on the phone since cam56: 146 pixels a bar from a fresh start, no button. The owner on rear photos at 1x: "Looks good" (2026-12-27).
- Trust list `out/cam19-24B156` (pinned); only `s9cam` differs from cam18's tools.

## Cameras: sharper pictures and the stabiliser (2026-12-26, cam46-cam47)

The owner on cam45's build: "not clear at all" (and iOS "feels pretty smooth"). **On the phone since cam47, trust `out/cam18-24B156/owner-trust.bundle` (pinned).**
**The owner's verdict (2026-12-26): the rear camera is better, the front one still quite bad; good enough for now as long as it doesn't crash or eat battery and processor. The rest belongs to the
final refinement: don't work on picture quality before that.**

- **Why it was soft, from s9cam's log of the owner's own two photos (no picture opened):** each colour was read between its own samples only, two raw pixels apart; the preview ran at 1/15 s
  and the flash photo at 1/30 s, hand-held; the stabiliser had no power, so the lens hung loose in its springs.
- **Conversion** (`fill_green`, `s9raw_convert_rows`): green is worked out at every raw pixel along edges, red and blue as differences from it, and photos are read with a cubic. On a made-up scene
  (`experiments/s9raw/sharp.py`) fine texture keeps 0.96-1.04 of its contrast in photos (was 0.55), small print 0.94 (0.47), daylight 31.7 dB (26.9). Same cost on the phone: 53 ms of processor a
  picture (50), 28 ms by the clock. The edge sharpening is half as strong now.
- **Shutter** (`s9raw_adjust`): 1/60 s until the gain is 4, 1/30 s until it is 16, and only then 1/15 s. The flash photo: 1/60 s, six pictures.
- **Stabiliser** (`steadyOn`, chip 0x24 on the lens motor's bus): supplies LDO15 (S2MPB02) and LDO7 (S2MPB03), reset through the PCAL6524 (0x22, TLMM 123/124) port 1 bit 6, then Lineage's
  commands. It answers as in Lineage: state 0x13, then 0x02. `debug.s9camois`: 0 off, 1 lens held in the middle, 2 steadied (default), from the camera's next start. Whether it helps in the hand
  hasn't been seen.
- **The flash does give light:** the owner's flash photo had level 134 where the room alone would have given about 27 at the same exposure.
- **cam46 panicked at the start:** `SYSCTL_INT` in a late-registered node ("Use sysctl_register_oid_early"). Use `SYSCTL_OID_MANUAL` with `sysctl_handle_int`.
- **Load in the owner's own use (cam47):** no crash, no GPU fault, no picture lost; about 4 of 8 cores' time while Camera is open, battery 31.6 -> 34.1 C over 46 s of both cameras.
- **The GPU stood at 520 MHz on the home screen, with nothing to do (fixed, cam48).** Something there, probably the Clock icon's second hand, draws 10 times a second (0.5 % busy), and each wait on it brought the
  governor's boost. Now waits stop counting after a second below 3 % busy (`quiet`, Sdm845GpuProbe.cpp). Same drawing in cam48: 257 MHz, 1.3 % busy, before and after Camera. What it saves in
  battery hasn't been measured, nor has scrolling been measured again.
- **For the final refinement, front camera first:** why the front one is worse (its focus motor had no power until 2026-12-27, see "Front camera: its focus motor"; nothing here was tuned for it), the sensor's 4032x3024 mode for photos (now 2016x1512, binned), lens shading, the lens position for the stabiliser (register 0x004c, which Lineage sends as the focus moves).

## Cameras: still photos of our own, and the flash (2026-12-24, cam35-cam39)

Trust `out/cam17-24B156/owner-trust.bundle` (pinned); s9cam on #30 is that build. **On the phone since cam39.** Not yet seen: a real flash photo, by a person.

- **Photos are 1920x1080** (were 1280x720). s9cam offers `CMIOExtensionPropertyStreamAsyncStillCaptureEnabled`; iOS then sends each shutter press to the *stream object*
  (`captureAsyncStillImage:options:completionHandler:`, hence `S9Stream`), and s9cam answers with a finished JPEG made of 3-8 pictures, in about 0.5-1 s (`S9Photo`, `-advance:`).
- **Two things in CMCapture had to change** (`board.toml`): `_registerStreamOutputHandlers` gave the still output the handler for finished files *in place of* the one for pictures, so every
  photo failed with -16802 ("stream->stillImageConfig.pixelBufferHandler"); and the still size was the most that fits into 4224x3024, now 1920x1080.
- **Flash:** the LED chip S2MPB02 (0x59) through the camera's I2C: lamp ~180 mA for metering and focus, then one flash of 1 A, at most 0.4 s, 2 s rest. "The light doesn't answer" in the
  klog means the chip refused. Seen with the bars (cam38): asked, lamp, focus, flash, saved, one flash a photo. The log shows the chip took the commands, not that light came out.
- **Auto:** Camera turns Auto into on or off by the device's `flashActive`, which is yes here in any light. A fixup passes Auto through, and s9cam flashes when the exposure it
  would use is more than 6 times a full frame. Seen with the (bright) bars: `flash 2`, no light. Auto in a dark room hasn't been tried on the phone, only on the Mac with made-up pictures.
- Camera's flash button is at 45 % across, 6 % down (`45064506`), Live Photo at 55 %. Camera is left on Auto (`CAMUserPreferenceDesiredFlashMode` 2; 0 off, 1 on).
- Off switch for all of it: `touch /private/var/s9dev/cam-nophotos`, then restart s9cam (back to the 1280x720 way).
- **Test script:** `out/tools/shoot.sh LOG OUT BARS TAPS...` opens Camera afresh, taps, and closes it. Lessons in it: s9sysctl reads a number with a leading zero as octal
  (`07030703` was a swipe that closed Camera); `cam-bars` is read only when the stream starts, so with Camera already open a "bars" photo is the real room; the test swipes (`50995040`) didn't close
  Camera in cam38, because the phone lay on its long side: iOS had turned, and the home bar is then on the long edge (SpringBoard's log: "the recognized edges (2) aren't supported").
  Not a fault (cam45): with `debug.s9tilt=1` (upright) two swipes up close Camera, and on its side one swipe from the right edge does (`99504050`). `s9hid menu` closes it either way.
- **Heat: mostly fixed (cam40-cam45, 2026-12-24).** Camera open 4 minutes in a dark room: battery +1.0 C (cam45), was +3.1 C (cam43) with the same load; left open 8.5 minutes in cam37 it had
  reached 45.6 C. Two parts, and the second did the cooling:
  - *Less work* (630 % -> 350-370 % of a core, all processes): cameracaptured 320 % -> 110-125 %. Its profile (cam40) was ~60 % `FigObjectDetectionMetadataGenerator`, the software stand-in for the face
    detection of Apple's image processor: a neural network on the CPU, every 25 ms. Now every 2 s, results kept 2.5 s (500 ms won nothing: one search takes about that long). 17 % was the QR
    search (`BWMetadataDetectorGatingNode`), 2 a second in place of 5 while no code is in view. Three `board.toml` fixups. Whether face boxes still show hasn't been looked at.
  - *Lower clocks:* the frame boost held the big cores at 2.4-2.8 GHz and the GPU at 710 MHz for the whole viewfinder. `s9camlimit=LLBBG` (Sdm845Thermal.cpp; sysctl `debug.s9camlimit`): while a sensor
    streams, little cores <= LL00 MHz, big <= BB00, GPU <= level G. Default 14144 (1.4 GHz, 1.4 GHz, 520 MHz), 0 off. Within one boot (cam44): hottest CPU sensor 76-78 C without, 64 C with;
    24.7 pictures a second with the bars against 24-25 without (17-20 before this work).
  - The battery's current says nothing here: it drifts with what the USB input gives. Compare temperatures.
  - Tools: `out/tools/camload.sh RUN SECONDS` (load, rate, profile with the entry `-cam-prof`); full stacks from `experiments/stacks/stacks.py`, as the profiler keeps 12 frames.
  - What is left, in % of a core: backboardd 115, cameracaptured 110, s9cam 85 (converting is 45-50 ms of processor a picture).

## Cameras: black in the owner's hands, and the crash behind it (2026-12-24, cam21)

The owner looked at Camera in cam20: black. cameracaptured had crashed twice (09:40:11 and :16), seconds after light first reached the lens; the
measurements before that had all been in the dark and missed it.

- **The crash:** a video output that wants motion data builds `BWMotionAttachmentsNode` with `tuningParameters` nil. They come from
  `CMCapture.framework/<model>/CameraSetup.plist`, the model being `unique-model` without "AP", and only `N104` exists: `D79AP` had taken it away.
  Two fixups in `board.toml` (0x1b0a75d88 and the string "V64s") make that folder N104 always. After a restart of cameracaptured the assert
  `FigCaptureCameraParameters.m:339` (no file) is gone. Which app or mode asked for motion data isn't known, so the crash itself wasn't replayed.
- **The way to the screen works:** with a file `/private/var/s9dev/cam-bars` on the phone `s9cam` asks for the sensor's own colour bars. Camera's viewfinder and the
  code scanner drew them in the right order and colours, and Camera went through Photo, Video and Portrait without a crash. Bars show nothing of the room, so
  screenshots are safe then. Remove the file afterwards.
- **Still not seen by anyone:** a real picture. Bars don't tell whether it's upside down, or how the colour balance looks.
- `s9cam` is `out/cam9-24B156` now.

## Cameras: the front camera, first try (cam10, 2026-12-24): one device with two streams, which iOS does not support; see "Front camera" above

- **Way chosen:** one CMIOExtension device with two streams, the back one first. `s9cam.m` has one `S9Camera` for each lens and answers `CMIOExtensionPropertyStreamPosition` (1 back,
  2 front); one runs at a time, as in the driver. Five `board.toml` fixups in CMCapture (the block "a front camera beside the back one"): each stream is asked for
  its position, and the source's name and ID go by the stream's number in the device, not the one flag. That needs no new code, unlike point 2 below.
- **Built:** `out/cam10-24B156` (trust hash in the 24B156 profile). Not on #30: `s9cam` there is still cam9's.
- **To test:** end the run only after copying cam10's `s9cam` over (the running trust list refuses it, so Camera is broken until the restart), then
  `TRUST=../unixnu-s9plus/out/cam10-24B156/owner-trust.bundle out/tools/next.sh cam26 cam27 xnu-ios27-cam 385`; with `cam-bars`: the back camera as before, then
  Camera's switch button. **To go back:** cam9's hash, bundle and `s9cam`; with cam9's one stream the five fixups should do no harm, but it answers no position
  (it would become a front camera), so take them out too.
- **Unknown:** whether the picture is the right way up, and Camera's mirroring.

## Cameras: what the front camera in iOS needs (2026-12-24, read in 24B156's CMCapture, nothing tried)

`_FigCaptureExternalCameraReplacesBuiltIn` gives one front-or-back flag for every outside camera (0 here: back). Three places use it:

1. **The port type** (`_CMIOExtensionFigCaptureStreamCreate`): at 0x1b10208cc `cbz w0` -> `b 0x1b10208f0` takes the path that asks each stream for
   `CMIOExtensionPropertyStreamPosition` (1 is back, anything else front). Its two port types are other ones, so also 0x1b1020950
   `ldr x8, [x8, #0x2b8]` -> `#0x2c0` (BackFacingCamera) and 0x1b102095c `#0x2e8` -> `#0x2e0` (FrontFacingCamera). `s9cam` then has to
   answer that property for each stream.
2. **The source's name and ID** (`_csu_createSourceInfoDictionariesFromAVCaptureSessionPlistForCaptureDeviceIDs`, 0x1b0e0ea20 and 0x1b0e0ebf0): the
   flag at [sp, #0x6bf] picks "Front Camera" or "Back Camera" and the ID. It has to come from the stream's port type instead, which the function
   only asks for later (0x1b0e0eb9c). That takes a few instructions of new code, not a changed one.
3. **`-[BWFigCaptureDevice initWithFigCaptureDevice:deviceID:]`** (0x1b0a7b0d4) drops a "Default" device's front camera when the flag is 1. With 0 it stays.

Not looked at yet: whether two such devices, or one with two streams, is what the vendor class wants, and Camera's switch button. The kernel's driver
already runs the front sensor (`camera` 0 in `s9camera.h`), one camera at a time.

## Cameras: autofocus (2026-12-24, cam20)

- **The motor:** AK7374 at 0x0c on TLMM 89/90 (Lineage's i2c@890000), supplies S2MPB02 LDO14 3.3 V and LDO10 1.8 V. `00 00`, `00 2c`, `02 00` wake it; a
  position is `00 hh ll`, 9 bits at the top (from the I2C trace of Lineage's camera, `out/cam/trace-i2c.txt`, where bus 28 is this one).
  `Sdm845Camera.cpp` steps it down to 88 and puts it in standby before the power goes. If it doesn't answer, the camera works without it.
- **The search** (`s9raw_refocus` in `s9raw.c`): contrast in the middle third, 100 to 420 in steps of 20, then steps of 5 around the best. It searches again
  when the picture has changed for half a second; with nothing to focus on it goes to 172, Lineage's place in the dark.
  `experiments/camera/s9raw-test.c` checks it against simulated scenes (all right, within 10 positions).
- **cam20:** every command was acknowledged; the first search took about 1.8 s and, the lens in the dark, ended at 172. **Not checked:** that the lens
  really moves and a real scene comes out sharp. The range is a guess from Lineage's 145-240.
- The driver and `s9cam` speak version 3 (`s9camera.h`): both must be from the same build.

## Cameras: a live picture in iOS (2026-12-24, cam12-cam19)

**Read the cam21 section above first:** the rates and delays here come from iOS's logs, which count pictures handed on, not pictures seen. The owner
saw a black viewfinder in cam20.

Entry `xnu-ios27-cam` (`s9cam=4`, `deny-exec=@c`), `s9cam` on #30 from `out/cam7-24B156`, payload with that build's `owner-trust.bundle`.

| | Pictures sent | Shown | Delay |
|---|---|---|---|
| Code scanner (cam19) | 30/s | passes all 30/s to the app | not measured |
| Camera's viewfinder (cam19) | 28/s | about 15/s | 0.1 s |

From iOS's own frame monitors, the lens in the dark (exposure at its limit). **Not checked:** the picture by eye (which way up, colours), taking a photo,
recording. No picture was saved and no screenshot taken. `experiments/camera/preview.sh RUN LETTER [BUNDLE]` repeats the measurement.

What stood in the way, in the order it was met. The fixups are in `board.toml`, each with its reason:

1. **The app died choosing a format** (cam12): AVFCapture wants the preset's format in the app's own pixel format. Fixup at 0x1ae153ffc.
2. **Camera saw no rear camera:** it asks MobileGestalt for the model, which comes from the device tree's `/product unique-model`, missing here.
   Now `D79AP` (iPhone SE 2: one rear lens). `N104AP` (iPhone 11) made Camera open at 2x and want an ultra-wide lens. **It still opened at 2x with `D79AP`** (until 2026-12-27, below).
3. **The session was refused, -12780** (cam13): a handler for depth on a stream without depth. Fixup at 0x1b0ada850.
4. **cameracaptured crashed 1-2 s after each start** (cam13), preparing the portrait shaders in CoreImage. Fixup at 0x1b0db8ce8.
5. **`s9cam` lacked two entitlements:** `iokit-user-client-class` IOSurfaceRootUserClient, and `tcc.manager.check-by-audit-token` for the camera, which
   Apple's ContinuityCaptureAgent has too: it lets it ask tccd whether the app may use the camera (iOS's own permission check stays).
6. **Camera's viewfinder was a 16x16 picture, 13 s late and falling** (cam15-cam17). Camera asks for a movable 4:3 crop inside the preview; its rectangle
   needs Apple's sensor data, came out empty and was rounded up to 16x16. The frames waiting there each held GPU buffers, and every submission checks
   all of them (up to ~300, 216 MB: 10 ms each), so it fell further behind. Fixup at 0x1b0e912c0: that crop is off. "First frame!" in the log did not
   mean a right picture; look for "intermediate pass to 16 x 16".
7. **`s9raw_convert`** took 58 ms a picture. Rewritten in passes the compiler vectorizes (the same output, compared on four sizes) and split over four
   threads: about 20 ms. `s9cam` also holds at most 5 pictures iOS hasn't released, and counts the ones it skips.

- **The limit now:** backboardd needs about 35 ms of GPU time to draw Camera's glass controls over the moving picture (cam18).
- **Seen once each:** cameracaptured crashed in AudioSession's `HandlePing` (cam15) and restarted by itself; tccd logged a non-fatal fault as Camera opened (cam19).
- **Profile:** entry `xnu-ios27-cam-prof` (`s9prof=cameracaptured`), then `experiments/scroll/prof.py`.
- **Next:** the look by eye; the front camera in iOS (port type at 0x1b10208cc), photos, telephoto (S5K3M3).
- **Telephoto (S5K3M3), what its driver needs (2026-12-27, from Lineage's device tree and register reads):** `kTele` in `Sdm845Camera.cpp` asks for its ID only, once, on `debug.s9tele=1` with no camera on. **It answers: 0x30d3, every time (cam57),** and all its supplies go off again; the other two cameras work after it. `debug.s9tele=2` streams 150 frames of its colour bars and logs numbers only, then clears the buffers.
  **First run (cam58): it streams, but not the frames we set up.** No link error and the same data in every buffer, yet 42 frames/s where the list says 30, every frame short of its last row, and rows that aren't 2520 bytes long. The other two cameras
  are as before. The test then learnt to read the
  sensor's own registers back and to log the CSID's last packet headers; `debug.s9telex` (register << 16 | value, one a write, 32 at most, 0 = none) tries other values without a restart.
  **Cause (cam59): a run of registers in one I2C write all goes into the first one** (0x0344 held 0x034a's value), so the size, the clocks and the address of the sensor's program were wrong. `sensorTable` packs such runs, which Sony's
  sensors take; for this one each register now goes alone. Tried with `debug.s9telex` on the size and clocks: 2520 bytes a line, as wanted, 21156 packets without an error. cam59 counted no whole frame: likely the CSID's line counters
  (0x370) that build switched on, off again now. Both changes in cam60:
  **it works: 150 frames at 30/s, none short, 338110 packets without an error, all eight bars exact, twice (also after the other cameras had run);** the other two cameras are as before. Lines in memory are 2528 bytes; the Bayer order is
  G R / B G. Not seen yet: a real picture, its focus motor. Next: how it reaches Camera.
- **The way for the telephoto: s9cam does the zooming (read in CMCapture 2026-12-27, nothing built).** A stream whose `availableProperties` hold `CMIOExtensionPropertyStreamZoom` gets iOS's zoom factor through `setStreamProperties:`
  (`_CMIOExtensionFigCaptureStreamCreate` adds `CMIOVideoZoomFactor` to what it supports, `isCMIOZoomFactorSupported`; `-[BWFigVideoCaptureDevice setZoomFactor:continueExistingRamp:]` then calls only `setCmioZoomFactor:`), and iOS
  itself stays at 1x. So no fixup, and iOS still sees one rear lens. It is all or nothing: s9cam must then crop for the preview, the videos and the photos at every zoom. Plan: offer it for the rear stream only; crop in `s9raw.c`; from 2x on
  read the telephoto (its own black level, colour, exposure and focus motor 0x1e), below it the main lens, with the last picture held while the sensors change over; stay on the main lens in the dark, as Samsung and Apple do.
  **First step on the phone since cam61 (`out/cam24-24B156`, pinned; only s9cam differs from cam23), off:** `s9raw_tone.zoom` crops the middle in `s9raw_convert_rows`, main lens only. s9cam offers the
  property only while `/private/var/s9dev/cam-zoom` exists (read once at its start), so without the file the camera is as before. A zoom change drops the pictures the noise reduction remembers, and a photo keeps the zoom it was asked at. On the
  Mac: 1x is byte for byte the old picture, and 1.1x to 10x are at most 1 % off the made-up scene's own values (`experiments/camera/s9raw-test.c`, `zooming`).
  **It works (cam61, bars): iOS sends 1.5, 2 and 1 (`VideoZoomFactor` in `setStreamPropertyValues`), and the bars are 217, 291 and 144 pixels, as they should.** After making or removing the file, end ContinuityCaptureAgent (s9cam) and
  cameracaptured (and Camera): cameracaptured asks what a stream can do only when it first meets it, and until then iOS goes on zooming by itself, which looks the same. **Ramps don't come through:** `rampToVideoZoomFactor:` to 3x was done by iOS on
  top of ours. By its code CameraUI's pinch passes no ramp duration, which ends in the plain `setVideoZoomFactor:`; the dial and a turn of the phone do ramp. Still to try: a real pinch, a photo and a video while zoomed.
  **Second step on the phone since cam62 (`out/cam25-24B156`, pinned, and its kernel), off:** the telephoto is camera 2 of `debug.s9cam` with its focus motor (0x0f, LDO12 2.8 V; the sweep's range and the resting place 256 are guesses), and s9cam
  changes to it from 2x on and back below 1.98x (`s9raw_lens`), crops by zoom / 1.97 there, and holds the last picture meanwhile. In the dark it stays with the main lens (the telephoto gets about a fifth of the light). Each lens keeps its own
  white balance. If the telephoto doesn't start, the main lens goes on; the file `cam-notele` keeps it out. All of it only with the file `cam-zoom`. Not there: its stabiliser, the two lenses' offset (parallax).
  **It works with the bars (cam62):** 1x and 1.5x from the main lens (144 and 217 pixels a bar), 2x and 3x from the telephoto (146 and 220: 2 / 1.97 and 3 / 1.97), back at 1x, twice; both lenses' motors answer, no frame short, no error. The
  picture stands still for about 0.9 s at each change (300 frames took 10.87 s instead of 9.97). Not seen yet: a real picture, its focus and colours, a photo or a video across the change.
  **The change without the pause (cam69, 2026-12-31, `out/cam30-24B156`, pinned, and its kernel).** From cold it cost supplies, reset and the whole start list each time. Now the telephoto gets ready beside the main rear camera
  (`gBeside` in `Sdm845Camera.cpp`: a few milliseconds of it between pictures, from the 20th picture on, 160 ms in all) and waits without streaming. At a change the other one starts while the first still gives pictures, and after a whole
  picture the decoder (CSID and IFE, reset) changes from one PHY to the other. s9cam goes on showing the lens it has until the first picture of the other. If the telephoto doesn't get ready, the old way with the pause is used (not seen
  to happen, so not tried). Measured: 11 changes, 35-58 ms from picture to picture (33 is normal), 113-201 ms from the request, no picture lost; a photo through each lens and the front camera on the bars; front and back; Camera after more than 10 idle minutes.
  After a change `rx` has bit 24 as well (0x14000ff), probably from joining in the middle of a picture; harmless so far. Heat: 271 s on the bars at 30 pictures a second, charging, battery 30.9 -> 37.1 C; between 34.3 and 36.6 C it rose 1.1 C a
  minute, cam63 at 15 pictures a second 0.9. What the waiting telephoto itself draws isn't measured. The owner: "Looks good" (2026-12-31; the log has only two changes on a real scene, at 08:50, during a test with the phone in the hand). A video across four changes
  is one movie, longest gap 103 ms (cam69, bars). The lenses' offset still makes the view jump.
- **Videos lost one picture in six; now fewer (cam70, 2026-12-31, `out/cam31-24B156`, pinned, and its kernel).** s9cam gives 30 a second, the movie had 25: iOS's H.264 encoder is software here, and the camera limit (`s9camlimit=14144`) holds the
  clocks down. By limit, 12 s recordings on the bars (`out/tools/videofps.sh`): 14144 25.4 and 25.3 a second; 14184 28.9 and 28.6; 18144 27.3; 16164 28.7; 18184 29.5 and 27.4; 18204 27.5. So the big cores go up to 1.8 GHz while a video is recorded
  (`kRecordingMhz`), and not for the viewfinder. s9cam sees it by the names and times in `DCIM/.MISC/Incoming`, where iOS writes the movie, and says so with `on` = 2 (`S9CAM_RECORDING`); it isn't root, and the sysctl stays root's. The
  microphone says nothing: iOS has it on whenever Camera is open. Now 27.8, 28.6 and 28.4 a second.
  - **A long recording got slower because the chip halved single cores' clocks when they were warm (measured in cam74, 2026-12-31); fixed the same day, see the end of this point.** Four minutes (`out/tools/longvideo.sh 240`), pictures in the first three: 1722 1633 1536, again 1695 1599 1532. A new
    recording right after one starts slow too (23 a second at 39 C battery), also after Camera was closed and opened; faster little cores change nothing. `debug.s9clock` (new: a read runs on each CPU for 0.2 ms and logs its cycle counter's rate as
    `s9clock:`): early in a recording every core has the step asked for, after 200 s (hottest sensor about 71 C) one to four at a time have exactly half of it (883 of 1766, 662 of 1324), others in between. A small calculation took 0.24 s of processor
    early and 0.33 s late. The step and 0x704 show nothing of it, so "LMh never throttled" in earlier notes was wrong, and earlier heat and speed figures above some 70 C may hold it too. It is LMh, the chip's own limiter: its settings below end it.
    *The fix (the owner's yes, 2026-12-31):* `lmhSet` in Sdm845Thermal.cpp does at 45 s what Linux's `drivers/thermal/qcom/lmh.c` does, by SMC (service 0x13, command 0x10): the functions CRNT, REL, BCL and THML on, profile 1 (command 0x01), then the
    thresholds arm 65 C, high, low half a degree under it. The thresholds alone (cam75) are answered with 0 and change nothing. `s9lmh=<C>` (60 to 95, 0 leaves LMh alone), `debug.s9lmh` while running; a restart brings the firmware's own back.
    Pictures a second by half minute, `out/tools/agetest.sh 200 60`: before 28.4 ... 23.4 and a second recording at 22 to 25; at 95 C (Linux's value, cam76) 28.4 ... 28.7, no core halved, hottest sensor 76.8 C, but 84.4 C during the start of iOS; at 80 C
    (cam76, by the sysctl) 28.8 ... 27.8, the second one 28 to 29, hottest 79.5 C. **80 C is the default (cam77): the start reaches 81.1 C, against 73 to 76 C with the firmware's own.** One start each. Our own trip at 75 C still lowers a cluster step
    by step (the big cores were at 1612 MHz at the end of that recording). Battery after 200 s: 39.2 C before, 39.4 at 95 C, 40.8 at 80 C from a start 1.3 to 1.7 C warmer; 42.2 C after the second recording, charging.
  - Heat: four minutes of recording, charging: battery 34.1 -> 39.6 C, hottest core 72 C.
- **The rear lens's dark corners (cam70, same tools).** `s9raw_convert_rows` makes up for 85 % of the falloff in Samsung's table (`lsc34` in `imx345tuned.bin`: green 3.35 at the corner; two sets, probably by aperture, and up to an eighth off a round
  curve), less with the sensor's gain and with our own brightening, as Samsung's tables do. On a made-up grey wall on the Mac the corners go from 99 to 141, the middle is 147, at no cost. Not looked at by
  the owner yet; the bars can't show it, as they are full or empty.
  *The telephoto's (cam80, `out/cam32-24B156`, pinned):* Samsung's table for it is `/vendor/lib/camera/s5k3m3tuned.bin` (Lineage; copied by `out/tools/androidpass.sh`, never in git): green 1.52 at the corner, round to 2 %, so all of it is made up for
  (`tele` in `struct s9raw_tone`). `experiments/camera/shading.py FILE` prints such tables and their curves. A grey wall made from the table itself, on the Mac: corners 126 -> 145, middle 146; at zoom 1.5 of its own 136 -> 146. On the phone
  only the bars (3x and back: nothing dropped, no crash); not looked at by the owner yet. Photos 2 s after a change of lens (`SHOOT=1 out/tools/realzoom.sh`, which stops Camera with a debugger for each zoom): the second
  tap of the first try gave none, s9cam was never asked; then 11 of 11.
- **Changing Camera's mode was slow (the owner, 2026-12-31: "massively lag"); fixed in cam81 (`out/cam33-24B156`, pinned, and its kernel).** With each change iOS stops the stream and starts it again 0.1 s later, and s9cam switched the sensor
  off and on: 0.5 s to the first picture, then focus (1.8 s) and exposure from the start, worse in the dark. Now the sensor stays on for a second after iOS stops the stream (`staysOn`, `stopStream`), and goes on with what it had if iOS starts it again;
  its pictures aren't looked at meanwhile. It goes off at once with a photo under way or when the other camera is asked for. For that second, and the first 30 pictures, `on` = 3 (`S9CAM_QUICK`) lifts `s9camlimit` from the processors.
  Camera's view closed, from its own log (`out/tools/modeswitch.sh LOG l r l r`, then `modetimes.py LOG`): 0.85, 1.04, 0.94, 0.86 s before; 0.60, 0.35, 0.43, 0.39 after, no new focus search. Still long, and iOS's own time: to Pano 1.27 s
  (it makes its panorama processor), away from Video just after a recording 1.02 s (the sound and the movie). Front and rear 0.65 and 1.2 s: another sensor has to start. Bars only, so the dark isn't measured; photos, a video, both cameras fine. The owner: "Much better".
- **Live Photos save their moving part, with sound (cam92, 2026-12-31; `out/cam39-24B156` and its kernel; colour bars only, the owner hasn't tried it yet).** iOS offered them all along (the format does say `IrisSupported`), but only the still was
  saved, a second late. Four things, three of them fixups in CMCapture (`board.toml`, each with its address and reason there):
  - *No pictures from before the shutter.* cameracaptured keeps the last 1.5 s as JPEGs from Apple's JPEG chip; without one it kept none ("there isn't enough video"). With compression rate 0 it keeps them as they are. That holds about 47 of s9cam's
    pictures, so s9cam lends up to 80 (`KEPT`), 5 while nobody keeps any, and frees them when the stream stops.
  - *The movie hung (cam83):* the step before the encoder may only have as many pictures out as the encoder is said to hold, a number for Apple's chip. The software encoder looks further ahead: now 45.
  - *The preview fell 3 to 4 s behind for 8 s (cam84 to cam91).* Not the encoder (19 ms of processor a picture on the Mac): it waited for pictures. The movie's scaler copied each one on the GPU, 1280x720 to 1280x720, in turn with the preview's. It hands
    pictures on untouched only if told to **and** if it doesn't look for a crop rectangle, which s9cam's pictures always carry (the whole picture). Its crop mode is now left alone and the other switch set instead.
  - *s9cam skips pictures* when iOS holds them for more than about 3 s, until it has caught up, and takes `s9camlimit` off for 5 s after a photo. It looks at the second longest hold: the face finder keeps one picture for seconds.

  | | cam84 | cam90 | cam91 | cam92 |
  |---|---|---|---|---|
  | Preview behind, at worst | 3.2 s, stayed | 4.0 s | 3.7 s | 0.7 s |
  | Movies (length, pictures) | 3.2 s, 61; 1.6 s, 43 | 2.7 s, 68; 1.5 s, 24 | 2.8 s, 66; 1.6 s, 47 | 2.8 s, 57; 2.9 s, 67 |
  | Making one | | 6.8 s | 4.5 to 5.9 s | 1.7 to 1.8 s |

  Then all modes in cam92 (`out/tools/allmodes.sh cam92 11`): three Live Photos 7 s apart (60 to 63 pictures each), two with the front camera (38 and 41 in 2.2 and 2.5 s), a video (27.6 a second), two time-lapses, a panorama, and a video across 2x and 3x:
  its bars have the right width at each zoom, so nothing is lost by leaving the crop out. No crash, no panic.
  Zoomed Live Photos, three at 3x and one at 2x: all saved, 53 to 69 pictures in 2.7 to 3.2 s (`out/tools/lz13.sh`; give Camera 4 s after the debugger lets go, or the tap is lost).
  Heat as before: four minutes of Camera with a Live Photo each minute, battery 35.3 -> 38.8 C while charging (33.2 -> 36.6 on 28 December), no core over 75 C; 48 to 54 pictures in each movie's 2.5 to 2.7 s.
  *Tried without gain:* the face finder in the background (QoS 9, cam90) only held its picture longer; the older networks of Vision (`s9face`, cam89) take the same 1.8 to 2.3 s of processor time a search.
  The fixup table is full: 111 of 111. cam84 to cam87 had 112, and the kernel dropped the last one (time-lapse's time base) with only "table full" in the log; `out/tools/next.sh` now refuses that.
- *Open: searchd crashed twice on 2026-12-31 (11:08, 17:05; iOS starts it again).* Both SIGBUS in `_dispatch_lane_serial_drain` (libdispatch+0xa710), queue "MQ: Set Attributes scheduler for spindle 0": it pops a dispatch_sync waiter's context from
  the stack of a thread (`setattr_runLoop`) that has left the wait, and calls through its overwritten first word: locationd's fault of 4 December (`docs/ios26-27.md`, G). That fix, `s9-wl-inner-discover.patch`, covers the 0x388 event for a thread that is
  blocked; the crashed process had no such line. A second hole, closed since cam82 by `s9-wl-inner-attach.patch`: when that thread isn't waiting yet, the event attached a woken knote that nobody deletes, so its next wait would end at once. *Not
  proven to be the cause:* in cam82's first 65 minutes, with photos and a video near the start, no crash, but no "nobody waits" line either. searchd's waits are now logged like locationd's: after another crash, look at the last `s9wl` lines of its pid.
- Short bursts at 2.8 GHz now reach 80 to 82 C, also without Camera (cam81, 810 s and 860 s into the run): LMh's new 80 C at work.
- **An entry without `s9bt=6` breaks Camera (cam71):** bluetoothd aborts over and over, and each time iOS restarts Camera's session (296 sessions of about 13 pictures). `xnu-ios27-cam-prof` was one; it is now `xnu-ios27-cam` with `s9cputop=5`
  instead of `exec-log=1`. `s9prof=` doesn't fit into the 1024 bytes with it.
  In a dark room (level 0 at full gain) it stayed with the main lens at 2x and 2.5x, as meant: one stretch of 1385 frames. So a try needs light. `out/tools/realzoom.sh 2 1` sets zooms in Camera and prints s9cam's numbers only.
  First use by the owner (2026-12-28, a dim room, at most gain): "zoom looks ugly". The telephoto never came on (too dark), so it was the main lens's noisy picture enlarged, up to 5x (about 400 of its 2016 columns). The ceiling on the noise
  s9cam believes (set for 1x, against a shaking hand) also held back the averaging over time: a zoomed picture has up to 1.75 times as much. **On the phone since cam63 (`out/cam26-24B156`, pinned):** the ceiling goes up with the zoom to twice
  (`s9raw_louder`), and a noisy picture of the rear cameras is smoothed 1, 2, 4 and from 3x on 8 apart (`s9raw_rounds`), preview and photos. Made-up scene (`experiments/s9raw/zoomed.py`): about half the noise from 1.5x to 5x, 1x as before. On the phone, in the
  dark (15 pictures a second): the smoothing comes on at 3x and 5x only, 25 -> 37 to 44 ms a picture, none dropped; battery 33.2 -> 36.6 C in 4 minutes of Camera. Not checked: a dim room at 30 pictures a second, where 33 ms is all there is, and how
  it looks to an eye. And Slo-mo says the light is too hot at 31 C: s9cam offers a flash for photos but no lamp for video (iOS has no such property for cameras of this kind), and Camera takes a lamp that
  isn't available for a hot one: in the video modes `-[CAMViewfinderViewController _isFlashUnavailableForMode:]` is just `!isTorchAvailable`, and that shows FLASH_DISABLED_MESSAGE. For a camera from an extension CMCapture has a way for the flash
  (`_cmioefcs_copyFlashSupportedProperty`) but none seen for the lamp, whose level it sets as `kFigCaptureStreamProperty_TorchLevel`. So a video lamp needs a change to iOS's code (all 105 text fixup slots are in use) that hands the level to
  s9cam; the driver can already do it (`light` = 1, 8 s at most, which video would need longer). The smaller way: no button, by `-[CAMCaptureCapabilities isTorchSupportedForDevicePosition:]`. The button is hidden since cam64 (below).
- **The owner's round of Camera's modes (2026-12-28: "better but still bad", "timelapse mode crashes the camera, pano doesnt pan when taking, and portrait keeps telling me to move closer"). On the phone since run cam64
  (`out/cam27-24B156`), the time-lapse's movie since cam65:**
  - *Time-lapse:* in dim light `-[CAMLowLightTimelapseCommand executeWithContext:]` sets the longest frame duration to 1/15 s without asking the format, and ours said 1/30 only: an exception, Camera gone. The format says 15 to 30 now, which is true, and
    time-lapse opens in the dark. *Its movie* is made afterwards by `nebulad`, which aborted every time: "Compression property ExpectedDuration is not supported for video codec type avc1" (the software encoder). A text fixup
    in CameraUI leaves the three hints out; tried first in the waiting `nebulad` (`out/tools/patchproc.py`): 20 pictures became a movie in Photos. With the fixup in the kernel (cam65) a new one of 13 pictures
    was in Photos about 20 s after the stop.
  - *Panorama:* ACTFramework (in Camera itself) won't start unless MobileGestalt's PanoramaCameraCapability is yes. With a yes it starts, but set up for an iPhone 11's 4032 x 3024 pictures (`N104/firebreak-Configuration.plist`), and crashes in
    `computeIntegralImages` on ours. Every value there can be set in the preferences domain `com.apple.act`: `ACTFrameWidth` 1280, `ACTFrameHeight` 720, `ACTPanoramaSliceWidth` 96, `ACTPanoramaMaxWidth` 5200 (`install/make-p30.sh`; on a phone
    with iOS: `/private/var/mobile/Library/Preferences/com.apple.act.plist`). Tried in the running Camera (`out/tools/panotest.sh`, without the last value): it starts and ran for 12 s; with everything in
    place (cam64) it recorded 13 s without a crash. The owner, cam66: "pano is fine".
  - *Portrait* needs a picture of the depth, which nothing here makes: hidden, front and rear. *The lamp button in the video modes:* hidden.
  - *Zoom:* the telephoto came on only below 1.6 frames of light. Of the same thing it gets 77 % of the main lens's light, on four times the pixels, so now up to 8 (and back at about 14). A zoomed photo is made of 8 pictures.
    The owner, cam66: "max zoom looks bad": the room was at 32 to 42 (7 to 17 lux; 1/15 s, 16 times gain, 1.3 times after it), so still the main lens, 5x from 400 of its columns. A made-up room (`experiments/s9raw/lenses.py`): even at 32 and 48 the
    telephoto is 3 to 4 times nearer to the truth. So up to 42 now, back at 245 of its own (it can be brightened to 256), smoothed by the whole zoom, and started with the right brightness. On the phone since cam67 (`out/cam29-24B156`, pinned); the change of lens works on the
    bars; The owner, in their room (2026-12-31): "Much better". Fresh installs get it too:
    `pull-firmware.sh` makes `s5k3m3.h`, `make-p30.sh` the file `cam-zoom` (2026-12-31: an image made with it holds the file, the panorama's settings and this s9cam;
    not booted, the same with cam31's s9cam later that day. `pull-firmware.sh` run from a fresh clone that day, `out/tools/pulltest.sh`: all its files, `s5k3m3.h` too, are the same as the ones in use).
  - The kernel holds 111 text fixups (`s9-text-fixup-dense.patch`), all used since cam92.
  - *Camera black after some idle minutes (cam65, the owner's next try):* launchd gives ContinuityCaptureAgent, which `s9cam` stands in for, 6 MB: a soft limit while it is busy, a hard one once iOS counts it as idle. Opened 8.5 minutes after the
    last use, the first picture went over it: `exit: pid 187 s9cam status 0x9 reason 1:7` (jetsam, per-process limit). launchd starts it again, but Camera holds the dead one ("Viewfinder still closed ... RuntimeError") until Camera
    itself is closed in the app switcher. Tests that reopen Camera within seconds never see it: `out/tools/idleopen.sh` after 10 idle minutes does. Fixed since cam66 (`out/cam28-24B156`): s9cam holds an XPC transaction for life; opened after 11 idle minutes it goes over the 6 MB and lives.
  - *Slo-mo* showed "720p 240", but s9cam gives 30 pictures a second at most (about 40 ms of work each, where 240 leave 4), so it was never slow motion: no longer offered since cam78 (2026-12-31), one fixup in CameraUI's
    `initWithHostProcess:` (`board.toml`, 0x1bf602060) past the two HFR answers. Checked with `out/tools/modes.sh`: the dial is Time-lapse, Video, Photo, Pano; a video and a time-lapse were saved, no crash.
  - `out/tools/modes.sh` goes through Camera's modes on the sensor's colour bars and keeps pictures of the controls only.
  Its start list holds a 414-word program for the sensor (operation 1, all to 0x6f12), which `sensormodule.py` used to leave out; the same script still gives the other two lists byte for byte. Mode 4, 2016x1512: 1637 lines of 9753 at
  480 MHz, 30/s; gain 32 = 1x; margin 28. `out/cam/s5k3m3.h` is made by hand from `com.qti.sensormodule.3_s5k3m3.bin`; without it the kernel builds the ID test only. CCI master 1, address 0x5a >> 1 = 0x2d, 16-bit values, ID register 0x0000 = 0x30d3; MCLK0 (TLMM 13, shared with
  the rear one, so never both at once); CSIPHY1; reset on the PCAL6524's port 1, bit 5 (the stabiliser's is bit 6). Supplies, all of the S2MPB02: LDO11 2.8 V (reg 0x28, 0x58), LDO7 1.8 V (0x24, 0x30), LDO3 1.0 V
  (0x20, **0x20**), LDO6 1.8 V (0x23, 0x30), in this order. Its LDO1-5 step 12.5 mV from 0.6 V, the others 25 mV: read from the chip under Lineage with `i2cget`, all 18 agree. Focus motor at 0x1e (8-bit) on the front one's bus.
  Modes in `out/cam/s5k3m3.h` (2016x1512 is regSetting_466). Open: how Camera would pick it (a 2x step needs a second device).

## Cameras: how iOS takes one (2026-12-23; run since, see above)

The note below called iOS's side the hard, unknown part. It isn't: iOS can take its cameras from a program.

- **The way in.** cameracaptured's `BWFigCaptureDeviceVendor` also takes CMIOExtension devices (CoreMediaIO's camera extensions, as on the Mac).
  `FigCaptureExternalCameraReplacesBuiltIn` is true when `kern.hv_vmm_present` is 1, which it is here (board.toml `vmm-present`): an outside
  camera then counts as the built-in "Back Camera" with the generic `CMCapture.framework/iOS/AVCaptureSession.plist`. No patch needed.
- **How a program announces itself.** cameracaptured publishes the XPC event stream `com.apple.cmio.registerassistantservice.system-extensions.matching`;
  a launchd job listening there answers with an endpoint. Continuity Camera's agent (`com.apple.cmio.ContinuityCaptureAgent`) is such a job
  and has no use here, so `deny-exec=@c` (`s9-cam-preset.patch`) runs `s9cam` in its place.
- **`package/s9tools/s9cam.m`:** one device, one stream, 1280x720 NV12 at 30 a second, a moving test picture. Built by `build-devtools-ios.py`
  into `out/cam1-24B156`; trust list `owner-trust-gpu0069-cam.bundle` there (in the profile's list). Entry `xnu-ios27-cam`.
- **Limits seen in the code:** in this mode every outside camera is a back camera; the front one would need a text fixup
  (`_CMIOExtensionFigCaptureStreamCreate`, port type at 0x1b10208cc). Its first-unlock stall (cameracaptured) may change too.
- **Then the hardware:** steps 1 and 2 below (power, CCI, CSIPHY, CSID, IFE raw dump, demosaic), with frames handed to `s9cam`.

### The hardware, stage 1: the front sensor answers (2026-12-23, cam6)

`package/Sdm845Camera.cpp`, `s9cam=1` (entry `xnu-ios27-cam`, off in the everyday one): 20 s after the start it powers the front camera, reads
its ID over the camera's own control bus and switches it all off. cam6: `front sensor id 0x320 (IMX320)`.

- **Sensors:** main Sony IMX345, front Sony IMX320, telephoto Samsung S5K3M3, iris S5K5F1SX. The front one is first: no stabiliser, but a focus motor (found 2026-12-27; "Front camera: its focus motor").
- **Front wiring:** CSIPHY 2 (0xac67000), CCI master 1 (TLMM 19/20), address 0x10, MCLK2 on TLMM 15, reset on TLMM 12; supplies S2MPB02 LDO13 2.8 V,
  LDO6 1.8 V, LDO5 1.05 V. In Lineage it runs through CSID0/IFE0 and already uses the raw path (RDI0, 2640x1980 RAW10) beside the ISP's.
- **The trap (cam1-cam5):** the sensor was silent with every LDO reading "on". The S2MPB02's two 1.3 V bucks and its 3.5 V boost, which feed
  LDOs, are always on in Lineage and off under iOS (registers 0x0b, 0x0d, 0x0f, bit 7). Found by comparing the chip's registers in both systems.
- **Register tables:** the vendor's own files (`/vendor/lib/camera/com.qti.sensormodule.*.bin`) hold each sensor's power order, sizes and
  register lists; `experiments/camera/sensormodule.py FILE [OUT.h]` reads them. IMX320: 85 writes a mode (2640x1980, 3264x2448, 816x1456, 800x600)
  after 26 at the start. They stay in git-ignored `out/cam`.
- **Clocks seen in Lineage with the front camera on:** MCLK2 24 MHz (PLL2 960 MHz), CCI 37.5 MHz, CPHY RX and CSID 384 MHz (PLL3), CSI2 PHY timer
  269.3 MHz and IFE0 404 MHz (PLL1), slow AHB 80 MHz, fast AHB 200 MHz.
- **Never read `/sys/kernel/debug/clk/clk_summary` in Lineage with the screen off:** the display PLL's read deadlocks with the clock lock held, and
  storage waits on it (2026-12-23; only `echo b > /proc/sysrq-trigger` helped). The per-clock files under `clk/<name>/` are fine for running clocks.

### Stage 2: a whole raw frame (2026-12-23, cam7)

`s9cam=2`: the front sensor runs at 2640x1980, RAW10, 30 frames a second, and a complete frame lands in memory. cam7 used the sensor's own colour
bars (test pattern 2) and logged numbers only: `6557760 bytes written`, lines 3312 bytes apart (3300 of data, 16-byte aligned), rows two apart
identical, no overflow, no violation, no SMMU fault.

- **Path:** two D-PHY lanes (0 and 1, 1362 Mbit/s each) -> CSIPHY 2 -> CSID 0 (data type 0x2b, payload only) -> IFE 0 RDI 0 -> write master 0. Register values
  follow mainline's camss (camss-csiphy-3ph-1-0.c, camss-csid-gen2.c, camss-vfe-17x.c) and match what Lineage's own driver logs on this phone
  (`echo 16777215 > /sys/module/cam_debug_util/parameters/debug_mdl`, 0 again afterwards).
- **Clocks:** one PLL is enough. PLL2 (960 MHz, halved to 480) gives MCLK2 24 MHz, the PHY timer 240 MHz, and lanes, CSID and IFE 320 MHz.
- **Memory:** the IFE's four streams (0x808, 0x810/8, 0xc08, 0xc10/8) get an SMMU bank that maps the frame buffer only.
- **One frame, not ten:** the write master takes the next frame only after a new address and a register update; the driver gives it one address.

### Stage 3: video, and the way to iOS (2026-12-23, cam9)

`s9cam=3`: 150 frames of colour bars in 4944 ms, longest gap 35 ms, each in the buffer the driver expected, 0 given up, no overflow or SMMU fault.

- **The IFE queues addresses**, one frame each. cam8 wrote the first one twice, and every later frame landed one buffer behind ("149 unfilled").
  A mark in each buffer's last pixels checks this on every frame.
- **`sysctl debug.s9cam`** (`package/s9tools/s9camera.h`): write starts, stops and sets exposure and gain; read waits for the next raw frame. It asks for
  the entitlement `org.unixnu.s9cam.frames`, which only `s9cam` has; a root shell gets "Operation not permitted" (cam8). Two seconds without a read
  switch the camera off. `s9cam=4` is the same without the five-second test.
- **Colour:** `package/s9tools/s9raw.c` turns 2640x1980 raw into 1280x720 video (2x2 binning, the middle 16:9), with automatic exposure and white
  balance. `experiments/camera/s9raw-test.c` checks it on the Mac with made-up pictures: bars, a grey wall under a lamp, the exposure loop.
  The black level (64), the colour matrix and the gain formula are assumed, not measured on this sensor.
- **`s9cam`** uses both now, and falls back to the test picture without the driver. Built in `out/cam2-24B156`.

### Stage 3, continued: the main rear camera (2026-12-23, cam11)

The Sony IMX345 runs on the same path: ID 0x345, 150 frames of 2016x1512 (binned) in 4965 ms, none lost, lines 2528 bytes apart, the same colour
layout as the front (green-red over blue-green). `Sdm845Camera.cpp` now holds one description per camera (`kFront`, `kRear`); one runs at a time.

- **Rear wiring** (Lineage's trace and device tree): a second power chip, S2MPB03, at 0x56 on TLMM 11 and 74, LDO n in register 2 + n; six supplies in
  the order LDO3, 1, 6, 2, 5, 4; reset TLMM 25; MCLK0 on TLMM 13; CCI master 0, address 0x1a; CSIPHY 0, four lanes.
- **CCI at 400 kHz**, up to 8 registers in one write: the rear sensor's start list has 3463. In a master's MISC register the hold time is bits 7:4 and
  the spike filter bits 3:0; with them wrong, every read returned the address just written (cam10).
- **`rx 0x4000ff`**: bit 22 is a second data stream, probably the sensor's focus pixels. Nothing takes it yet.
- **`s9raw.c`** fits either sensor's width to 1280, and **`s9cam`** shows the rear camera ("Back Camera" to iOS). Built in `out/cam3-24B156`.
- The kernel also builds without the vendor's lists (then `s9cam=` only reads the IDs).


## Camera: the path (2026-12-17, the hardware; iOS's side is answered above)

- **The hardware (Lineage's device tree, read with an unrooted adb shell):** Qualcomm's Spectra camera subsystem. CCI at 0xac4a000
  with four sensor nodes (`qcom,cam-sensor@0/1/2/4`: rear wide and tele, front, and the iris camera), three flash nodes, four
  CSIPHYs (0xac65000-0xac68000), CSID0/1 and a CSID-lite (0xacb3000, 0xacba000, 0xacc8000), CPAS (0xac40000), CDM, the IFE ("cam-isp"),
  ICP (the ISP's firmware processor, with IPE/BPS), JPEG, FD, LRME and the camera clock controller at 0xad00000. Lineage runs it
  through Samsung's camera HAL (`sec-camera-provider-3-0`); the sensors' register tables live in that HAL and the vendor kernel,
  not in the device tree. The sensor names and I2C addresses need a rooted read (`adb root` with Rooted debugging) of the
  `qcom,cam-sensor@N` nodes and `dmesg` at camera open.
- **What iOS does now:** `cameracaptured` runs and finds no camera: "FigCaptureModelSpecificSupport ... Failed to create plist url"
  and "FigCaptureCameraParameters ... sensorIDDictionary" asserts. It wants Apple's camera driver (AppleH1xCamIn, the ISP's
  IOUserClient) and the model's camera plists, none of which exist for this board.
- **The work, in order:** (1) a kernel driver that powers the camera block (camcc, CPAS, the GDSCs), talks to one sensor over
  CCI, and streams its raw Bayer frames through CSIPHY -> CSID -> an IFE raw dump into memory (no ICP firmware: the IFE's raw
  path needs none); (2) demosaic and colour in software or on the GPU; (3) an iOS-side source: either an implementation of the
  camera driver interface cameracaptured expects (undocumented, Apple's own ISP protocol), or a virtual capture device at a higher
  layer. Step 3 is the hard, unknown part; steps 1-2 are a Linux-sized port (drivers/media/platform/qcom/camss has sdm845 support
  for CSIPHY/CSID/VFE). Several weeks at least; not started.
