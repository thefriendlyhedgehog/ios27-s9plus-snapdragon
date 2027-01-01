# Installing iOS 27 on a Galaxy S9+ (SM-G965U1)

This guide installs **iOS 27.2.1 (24B156, built for iPhone12,1)**, the newest iOS Apple signs as of 2026-12-12, on a Snapdragon
Galaxy S9+ (`star2qlte`). It boots through U-Boot, Mu-Silicium UEFI, rEFInd and [UniXNU](https://github.com/UniXNU/UniXNU), and
it keeps Android (LineageOS) on the phone beside it. It is a research port. Read "What works" before you start, and read the
whole guide once before you run anything.

> **Apple's software isn't in this repository and must never be added to it.** You download the IPSW from Apple yourself (the
> build scripts fetch it from Apple's own URL), and everything made from it stays on your own machine and your own phone.
> This repository holds only the source code that is ours, the build scripts, and patches.

## What works (2026-12-31)

| Part | State | Notes |
|---|---|---|
| Boot to the home screen | works | About 2 min 40 s from power-on to the home screen; the first boot after install takes longer (the migration installs the apps). |
| Display | works | The UI renders on the Adreno 630 through Metal (metal2vulkan over Mesa's Turnip), 8-bit frames straight to the panel. The panel refreshes at 60 Hz (`s9autorefresh=1`); home screen swipes run at about 30 frames/s and scrolling Settings at about 20–34 frames/s (29 on average) (`s9cpuboost=300` raises the CPU clocks while frames are drawn), so it still lags. Brightness: iOS sets the panel's level over DSI (DCS 0x51, `package/Sdm845Backlight.cpp`) and fades it down at display-off and back at wake; `s9backlight=0` turns it off. Automatic brightness works too (see Sensors). |
| Screen layout | works | iOS runs at 440 x 844 points (3x), scaled to the panel's full width, with about 100 black rows at the top and at the bottom so that the round corners cut nothing off (`dpu-letterbox-w=`/`-h=` change the size). The home screen is 5 x 6; for iOS's usual 4 x 6 remove the `5de68e0` line from board.toml's `text_fixups`. **Updating a phone that ran an older build:** iOS keeps old answers about the hardware (screen size, whether there is a camera) in MobileGestalt's cache. Reset it once from the shell, `echo "mgreset $(/private/var/s9dev/bin/s9sysctl -n debug.s9boot)" > /private/var/s9dev/run/mgreset`, wait for `s9mgreset: MobileGestalt's cache removed (0)` in the kernel log, and restart. A fresh install doesn't need it. |
| Touch | works | Samsung S6SY761, set up as Samsung's own driver does since 2026-12-22 (touch, palm and wet modes). In one session it took touches for 110 s without a gap; before, it went quiet after 15-40 s. Longer use hasn't been checked. |
| Keys | works | Power, volume up/down and Bixby. There's no Home button: use the on-screen gestures. |
| Apps | works | The 56 system apps (Safari, Notes, Mail, Maps, App Store, Camera…). JavaScriptCore's JIT works. No App Store apps: they need an Apple Account (next row) and are encrypted with FairPlay, whose service (`fairplayd.H2`) doesn't work on this phone and is replaced by a stand-in. |
| Apple Account | **doesn't work** | Signing in fails, tried by the owner. Apple checks for a genuine device identity from Apple's own hardware, which this phone doesn't have, and this project doesn't fake one. So no iCloud sync, iMessage, FaceTime, Find My or App Store downloads. |
| Storage | works | iOS lives in two partitions carved from `userdata` on the phone's UFS. |
| USB | works | The Mac sees an iPhone; it pairs without a tap, and `dev-ssh.sh` gives a root shell over USB. |
| Battery level, clock, thermals | works | The MAX77705 fuel gauge feeds iOS's battery level. The clock comes from the PMIC's RTC (see "The clock"). A CPU governor and a 75 °C limit hold the temperature. |
| Charging | works at 5 V; 9 V not tested | Measured 1.9 A into the battery from a USB-C computer port, with Samsung's temperature limits. The phone asks 9 V chargers (USB PD, Samsung AFC, QC 2.0) for more, which no wall charger has confirmed yet. Charging stops at 100 %. |
| GPU faults and hangs | recovered | A GPU fault or hang resets the GPU, and the UI comes back. |
| Wi-Fi | partial | iOS's own Wi-Fi service drives the BCM4361 (`s9wifi=7` in the everyday entry): it switches the radio and scans both bands. Joining from Settings works, with internet, and the phone rejoins by itself after a restart (tested on a WPA2/WPA3 network, and on a fresh install 2026-12-26). No WPA3-only networks, which this firmware can't do: iOS lists them, then says a password is required. It needs the Wi-Fi firmware from section 7. |
| Web pages | works | Safari loads pages, images and scripts included, with one iOS check relaxed for its three helpers: see section 8 before you use it. Address-bar suggestions probably don't work. |
| Sensors | partial | Accelerometer, gyroscope and compass work in the everyday entry, and apps turn to landscape (tested with made-up tilts, not yet by hand). Automatic brightness works: the screen follows the light sensor (Settings, Accessibility, Display & Text Size turns it off). Raise to wake is in place, but nobody has tried it by lifting the phone yet. Other sensors not yet. |
| Bluetooth | partial | iOS's own Bluetooth stack runs on the chip: Settings shows Bluetooth on, the phone is discoverable and scanning finds nearby devices (`s9bt=6` in the everyday entry, bluetoothd text fixups in board.toml). A low-energy mouse pairs and its movements reach iOS (the pointer shows only with Settings → Accessibility → Touch → AssistiveTouch on, as on any iPhone; the pointer works and the mouse reconnects by itself; staying connected while it lies still is fixed but not confirmed yet). A Data volume that first booted without Bluetooth needs MobileGestalt's cache reset once (HANDOFF-ios27-usable.md, mg2). Low-energy scanning and pairing work since 2026-12-22. |
| Sound | speakers and microphone work | In the everyday entry since 2026-12-26 (section 10): iOS's own sounds and YouTube in Safari play through both speakers, and the volume buttons work (the owner's ear, 2026-12-26). It needs one exception in iOS's sandbox: see section 10. The main microphone, at the bottom, records in Voice Memos and in Camera's videos (the owner, 2026-12-27). Not working: the other microphones, wired headphones (nothing written: the owner has none to test with), and calls' earpiece alone. Dictation can't work: Apple's servers and its speech files both want a real Apple device, so its switch and key are absent. Not tried: other apps' recordings, long songs, Bluetooth sound. |
| Vibration | works | In the everyday entry: iOS's haptics (home screen menus, the keyboard) are felt as short taps (2026-12-26). The strength is held at Samsung's normal level, and a run is cut after a second. |
| iPhone Storage in Settings | not yet | Shows "Zero KB of Zero KB used". iOS wants volumes made with APFS clone mapping. `sudo CLONE_MAP=1 install/make-p30.sh …` makes them so, but no phone has booted from such an image yet. |
| Settings icons | works | Every row in Settings' sidebar and on the General, Screen Time and other pages checked has its full icon (2026-12-19). It needs a GPU bundle built from this tree: older ones told iOS the wrong row alignment for IOSurface textures, and some icons lost their symbol. iOS caches icons, so a phone that ran an older bundle keeps the blank ones until LaunchServices' icon cache is reset once (`experiments/icons/reset.sh`); one restored from an older install also needs MobileGestalt's reset (HANDOFF-ios27-usable.md, mg2 and iconreset2). A fresh install needs neither. |
| GPS | not yet | In the test entry `xnu-ios27-mss` the kernel starts the modem, and its GPS engine runs and searches for satellites. It has heard none so far, but Android on the same phone in the same spot (indoors, at a window) heard none either. `s9gps` (in the devtools, entry `xnu-ios27-gps`) passes positions to iOS: a made-up place reached Location Services correctly (2026-12-19). It has to be started by hand, and Location Services switched on in Settings. |
| Cellular | not yet | The same test entry brings the modem up: it hears LTE and waits for a SIM. iOS has no driver for it. |
| Camera | partly, test entry only | In the entry `xnu-ios27-cam` (section 9): the main rear and the front lens, photos (1920x1080), videos (1280x720, with sound), the flash, focus and the rear lens's stabiliser. From 2x on the telephoto takes over without a pause, except in near darkness. Live Photos save a movie of 2 to 3 s with sound (checked on the sensor's test picture only). Panorama and time-lapse work; Portrait and Slo-mo aren't offered, as the port can't do them. The owner's verdicts (2026-12-27 and 28): rear photos "looks good", front camera and zoom "much better", "pano is fine". 15 (dark) to 25-30 pictures a second; about half the processor while it is open, with the clocks limited so it warms only slowly. Videos get about 28 pictures a second, also after four minutes; the phone gets warm by then (battery about 40 °C while charging). It needs GPU bundle 0070 or later. Not there: Portrait (hidden: nothing measures depth), the video modes' lamp (hidden), real slow motion (hidden: the cameras give 30 pictures a second, Slo-mo wants 240). |
| Sleep | partial | The screen switches off fully when iOS locks (Power button or auto-lock) and comes back on the next press (`s9dispoff=5`). Don't use the older modes: with `s9dispoff=3` it stays black after waking, and `s9dispoff=1` could show a bright white and green screen and heat up while locked. `s9dispoff=4` keeps the panel on at a dim level. With the screen off, storage and Wi-Fi sleep and work moves to the small cores: about 5 % of the battery an hour, half of what it was (measured over minutes, not yet over a night). The phone still doesn't suspend, so it drains faster than Android when locked. |

The everyday entry, `xnu-ios27-user`, has no time limit: the kernel feeds the hardware watchdog for as long as it runs, so a
kernel hang still resets the phone, into Lineage, within about 30 s. Tested 2026-12-12 (`m4-ios27-user1`): up over 95 minutes
with 18 app opens, SpringBoard and backboardd never restarting. The other entries in the UniXNU menu are test entries; most
of them reset into Lineage after 10–25 minutes.

Since 2026-12-18 the everyday entry also sets `m2v-dontcare=discard` and `m2v-gmemdrop` (8 since 2026-12-21: 7, and a full-screen
pass of 64 or more draws is drawn straight to memory instead of tile by tile). In full-screen render passes, Turnip
(`patches/mesa/turnip-gmem-drop-unwritten.patch`) leaves out of tile memory the scratch targets a pass never writes, so
those passes run in 18 tiles instead of 69. Mode 7 also guesses at the start of each pass, from how that render pass behaved
before, which loaded targets it will never write, and leaves those out too; a wrong guess sends that pass to system memory.
A GPU bundle built from this tree has these patches. If #30 holds one from before 2026-12-21, use `m2v-gmemdrop=7`: it doesn't know 8.

Three kernel patches do the rest, on by default: `s9-big-cores.patch` and `s9-idle-wfe.patch` (since 2026-12-19) put the UI's
work on the fast cores, and with `s9-take-touched.patch` (since 2026-12-21) the GPU driver cleans from the CPU caches only the
shared pictures' pages that a CPU touched since the last clean, instead of all of them (16 MB) at every frame. `s9touch=0`
turns that off. With all of it Settings scrolls at about 20–34 frames/s, 29 on average, and the home screen at about 30.

Since 2026-12-26 the port also uses several fixes from the Exynos S9+ port
([danstronics/ios27-s9plus-exynos](https://github.com/danstronics/ios27-s9plus-exynos), MIT, on Scion's kernel): Swift timers end on
time (iOS assumes Apple's 24 MHz counter, this phone's runs at 19.2 MHz), a still home screen redraws once a second instead of ten times,
the Stocks widget no longer takes a whole core after each start, and Control Centre opens about a quarter sooner. **One trade-off:
VoiceOver doesn't read what is inside widgets.** To have it back, remove the three `dyld_shared_cache_arm64e.03,27f…` lines from
`text_fixups` in `UniXNU-star2qlte/board.toml` and build the payload again.

## Before you start

### You need

- **A Galaxy S9+ SM-G965U1 (or SM-G965U) with an unlocked bootloader.** The Exynos S9+ (`star2lte`, SM-G965F) is a different
  phone and won't work. The Snapdragon US models aren't officially unlockable, and unlocking them is outside this guide. This
  phone runs bootloader `G965U1UES9FUB1`, which reports `ro.boot.flash.locked=0`.
- **LineageOS (or another rooted Android) and OrangeFox recovery on the phone.** Lineage is where the phone returns after a test
  boot or a hang, and the install steps use its root adb. OrangeFox is used for the partition change. See the top-level
  `README.md`, "OrangeFox".
- **A microSD card** (8 GB or more). The install reformats it.
- **A Mac with Apple silicon**, macOS 26 or newer, and **Xcode** with its iOS SDK. About 120 GB free on the drive the build uses.
- **A Linux machine** (or a Linux VM) for the one-time UEFI build (Mu-Silicium).
- **USB-C cable.** USB is the only way to reach the phone from the Mac while iOS runs.

### Rules that keep the phone recoverable

- **Never flash stock firmware with a BL or AP bootloader through Odin.** Your unlock depends on the bootloader you have now.
  Only ever write `boot`, `recovery`, `cache`, or the OS partitions this guide names.
- **Never flash with a PIT file or tick "re-partition".** That puts the stock layout back and deletes the iOS partitions.
- **Back up `efs` (your IMEI) first,** from OrangeFox: `dd if=/dev/block/by-name/efs of=/sdcard/efs.img`, then copy it off the
  phone and keep it private.
- **Download Mode stays available whatever you write to `boot`:** Volume Down + Bixby + Power.

### Privacy

The build makes files that identify your phone or you: `UniXNU/unixnu.local.toml` (your phone's random `unique_chip_id`),
the pairing record, the SSH key in `out/devroot-24B156/ssh/`, and `wifi.conf`. They're all git-ignored. Never commit them or
post them.

## 1. Get the source

UniXNU comes from its own project, at a fixed commit; this repository holds the port's changes to it as patches (`unixnu-s9plus/unixnu-patches`).

```bash
git clone <this repository> S9+
cd S9+
unixnu-s9plus/unixnu-patches/get-unixnu.sh     # clones UniXNU into S9+/UniXNU and applies the changes
```

Then make UniXNU's local configuration, with a random `unique_chip_id` of your own (16 hex digits):

```bash
cat > UniXNU/unixnu.local.toml <<EOF
[build]
device = "../unixnu-s9plus/UniXNU-star2qlte"
unique_chip_id = "$(openssl rand -hex 8)"
EOF
```

### Mac tools

```bash
xcode-select --install
brew install blacktop/tap/ipsw llvm cmake ninja unifdef mtools dtc meson pkg-config python@3.13 rustup heimdall android-platform-tools \
  aarch64-elf-gcc aarch64-elf-binutils gnu-sed make bison bash coreutils openssl@3 gnutls libimobiledevice libusbmuxd
rustup-init -y && rustup target add aarch64-apple-ios
rustup toolchain install 1.98.0 --component rust-src     # the Metal bridge: arm64e std is built from source
```

The GPU build also needs the LunarG Vulkan SDK for macOS (1.4.357.1 here, from vulkan.lunarg.com, installed to
`/usr/local`): Turnip's shaders are compiled with its `glslangValidator`, and the host checks include its `vulkan/vulkan.h`.

Tell the scripts which phone is yours. They write partitions, so they never guess, even with one device plugged in:

```bash
echo "<your S9+'s serial from adb devices>" > unixnu-s9plus/serial.local     # git-ignored
```

`ANDROID_SERIAL` works too, and the plain `adb` commands below need it. If both are set they must agree.

## 2. The boot chain (once)

These steps put U-Boot on `boot`, Mu-Silicium UEFI behind it, and rEFInd on the microSD card. They're the same for every OS
this repository boots. Each has its own README with the details.

1. **U-Boot** (`uboot-s9plus/README.md`, "Building" and "Flashing"). Build it on the Mac, then flash it from Download Mode:

   ```bash
   git clone https://github.com/u-boot/u-boot.git u-boot && git -C u-boot checkout 8649a54d301a
   (cd u-boot && git apply ../uboot-s9plus/patches/*.patch)
   OS_VERSION=<your ROM's> OS_PATCH_LEVEL=<your ROM's> uboot-s9plus/build.sh
   heimdall flash --BOOT uboot-s9plus/out/u-boot-star2qlte-boot.img
   ```

   The OS version and patch level must match your ROM's boot image (README "Bug 7"). Then install your ROM's own boot image as
   U-Boot's default OS, from Lineage with root: `uboot-s9plus/android/install.sh <your Lineage boot.img> lineage`.
2. **UEFI** (`uefi-s9plus/README.md`, "Files"). Build it on Linux, with Mu-Silicium at the version this port was built on (about 5 GB with its submodules; the port's files may not fit a later one).
   It needs Python 3, clang, lld, LLVM's tools, `aarch64-linux-gnu-` binutils, `mono` and `iasl` (the package is called `acpica` or `acpica-tools`):

   ```bash
   git clone https://github.com/Project-Silicium/Mu-Silicium.git ~/uefi/Mu-Silicium
   git -C ~/uefi/Mu-Silicium checkout 7a2ada19841a129f86fb791c0b9a710436c849a4
   git -C ~/uefi/Mu-Silicium submodule update --init --recursive
   python3 -m venv ~/uefi/venv && ~/uefi/venv/bin/pip install -r ~/uefi/Mu-Silicium/pip-requirements.txt
   TARGET=DEBUG uefi-s9plus/build.sh          # makes uefi-s9plus/out/Mu-star2qlte-debug.img
   ```

   Copy everything in `uefi-s9plus/out/` (the image and the `.efi` files, which the card needs) to the same place on the Mac, and install the image as an OS of U-Boot's:
   `uboot-s9plus/android/install.sh uefi-s9plus/out/Mu-star2qlte-debug.img uefi-debug`. It has to be the DEBUG build: its log is how the port's test tools see a boot. `timed-run.sh` looks
   for `Mu-star2qlte-debug-dsdt.img`; give it yours with `IMG=`.

   Built this way on 2027-01-01 (Arch-based Linux, clang 23.1.7, Python 3.14). iOS was started with the
   result once, loaded for that one start and not installed: eight cores, clocks, heat, touch and Camera as with the owner's installed UEFI of 2026-10-29.
3. **The microSD card.** With the card in the phone and Lineage up with root adb:

   ```bash
   ANDROID_SERIAL=<your phone's adb serial> uefi-s9plus/card.sh format    # wipes the card
   ```

   That makes the FAT32 ESP (`S9ESP`) and puts rEFInd on it (downloaded and checked by the script), with the UEFI Shell and S9Diag from step 2's build. Without those files it stops before it wipes anything.

Check it: restart Lineage holding Volume Down until Samsung's warning screen changes. U-Boot's menu shows `lineage`,
`uefi-debug` and the fixed entries. Pick `uefi-debug`: rEFInd comes up after UEFI's log.

## 3. The iOS partitions (once)

iOS needs two partitions on LUN 0, carved from the end of `userdata`. This shrinks Lineage's `/data` from about 50 GB to 24.75
GB. **Back up `/data` first** (`out/carve-backup/` held this phone's raw copy), and do it from OrangeFox with `/data` unmounted.
The exact steps this phone used, with LUN 0's sector size of 4096 bytes, are in `README.md`, "Root volume" (the carve) and
`docs/ios26-27.md`, "iPadOS 17 retired, and the LUN 0 re-layout" (the layout now):

| # | name | first block | last block | type |
|---|---|---|---|---|
| 29 | `userdata` | unchanged | 8264447 | unchanged (same GUID and name) |
| 31 | `unixnu-sysos` | 8264448 | 9772799 | APFS `7C3457EF-0000-11AA-AA11-00306543ECAC` |
| 30 | `unixnu` | 9772800 | last usable (15604702 here) | APFS |

From OrangeFox (adb shell, as root):

```sh
e2fsck -f -y /dev/block/sda29
resize2fs /dev/block/sda29 6487808
sgdisk --delete=29 --new=29:<its first block>:8264447 --typecode=29:<its type> --partition-guid=29:<its GUID> \
  --change-name=29:userdata /dev/block/sda
sgdisk --new=31:8264448:9772799 --typecode=31:7C3457EF-0000-11AA-AA11-00306543ECAC --change-name=31:unixnu-sysos /dev/block/sda
sgdisk --new=30:9772800:0 --typecode=30:7C3457EF-0000-11AA-AA11-00306543ECAC --change-name=30:unixnu /dev/block/sda
sgdisk --verify /dev/block/sda && e2fsck -f /dev/block/sda29
```

Read `sgdisk -i 29 /dev/block/sda` first and copy partition 29's first block, type and GUID into the second command exactly:
only its end moves. A different LUN 0 size (a UFS chip other than this phone's 59.5 GB Toshiba) moves the last usable block;
`make-unixnu-root-image.py` checks that both images fit and prints the commands for your layout.

## 4. Build iOS for the phone (Mac)

Everything here runs in `S9+/unixnu-s9plus` and `S9+/UniXNU` and writes only under their `out/` and `build/` folders
(git-ignored). Only step 5's firmware copy uses the phone, and only reads it.

1. **The OS images from Apple's IPSW** (about 11 GB read by range from Apple's server):

   ```bash
   python3 UniXNU-star2qlte/scripts/make-unixnu-root-image.py out/root-image
   ```

   It writes `unixnu-systemos.img` (for #31) and `unixnu-os.img` (for #30), checked against the profile's SHA-256 pins, and
   `unixnu-root.json` with the partition commands for your layout.
   The OS and SystemOS images are AEA encrypted in the IPSW: the script fetches each key with the `ipsw` tool and decrypts
   them with macOS's `/usr/bin/aea` into `out/root-image/ipsw/` (`141-08279-223.dmg` is the OS, `141-10128-235.dmg` SystemOS).
   Checked 2026-12-12: its `unixnu-systemos.img` is byte for byte what this phone's #31 holds (`5dd68405…`).
2. **Mount the decrypted OS and SystemOS images** read-only. The code-range and data steps below read them, and they unmount
   when the Mac restarts:

   ```bash
   mkdir -p out/mnt/os out/mnt/systemos
   diskutil image attach --readOnly --mountOptions nobrowse --mountPoint "$PWD/out/mnt/os" out/root-image/ipsw/141-08279-223.dmg
   diskutil image attach --readOnly --mountOptions nobrowse --mountPoint "$PWD/out/mnt/systemos" out/root-image/ipsw/141-10128-235.dmg
   ```

   Check with `mount | grep out/mnt`: two lines. A manifest built without them has about 4 files instead of 3,814, and that boot fails.
3. **The userland tools and the GPU plugin, each with the trust bundle that admits it.** Each bundle extends the one before it:

   ```bash
   (cd ../UniXNU && python3 scripts/bundle-ipsw-trust.py ../unixnu-s9plus/out/trust/os-root-24B156.trustcache \
     ../unixnu-s9plus/out/root-image/ipsw/141-08279-223.dmg.aea.trustcache ../unixnu-s9plus/out/root-image/ipsw/141-10128-235.dmg.aea.trustcache)
   python3 UniXNU-star2qlte/scripts/build-absentd-ios.py out/trust/os-root-24B156.trustcache out/absentd-24B156
   python3 UniXNU-star2qlte/scripts/build-devroot-ios.py out/absentd-24B156/owner-trust.bundle out/devroot-24B156
   OS_ROOT=out/mnt/os python3 UniXNU-star2qlte/scripts/build-devtools-ios.py out/devroot-24B156/owner-trust.bundle out/devtools-24B156
   (cd ../UniXNU && python3 scripts/prepare-gpu-sources.py && python3 scripts/build-turnip-darwin.py --target host &&
     python3 scripts/build-turnip-darwin.py --target ios27 && python3 scripts/build-adreno-metal-plugin.py --target ios27)
   python3 UniXNU-star2qlte/scripts/build-gpu-plugin-ios.py out/devtools-24B156/owner-trust.bundle out/gpu-24B156
   python3 UniXNU-star2qlte/scripts/build-audio-plugin-ios.py out/gpu-24B156/owner-trust.bundle out/audio-24B156   # sound and haptics
   ```

   `prepare-gpu-sources.py` fetches the pinned Mesa (with this port's recorded patches) and metal2vulkan into
   `UniXNU/.cache`, with Mesa's Python build tools; the host Turnip runs the plugin's first submission on the Mac, which the
   plugin embeds for replay on the phone. `build-devroot-ios.py` makes your SSH key for the debug shell (`out/devroot-24B156/ssh/id_ed25519`). Then put the final
   bundle's SHA-256 (`shasum -a 256 out/audio-24B156/owner-trust.bundle`) into the `trust_cache_sha256` list in
   `UniXNU-star2qlte/profiles/os/ios-27.2.1-24B156/profile.toml`: add it as one more entry, since the payload step refuses a
   bundle that isn't in the list (UniXNU's `profiles/os/ios-27.2.1-24B156` is a symlink to it).
4. **The code-range manifest** (where the kernel rewrites the A13 code the A75 can't run, page by page):

   ```bash
   python3 UniXNU-star2qlte/scripts/s9-code-ranges.py --output out/audio-24B156/S9CodeRanges-24B156-audio.bin \
     out/mnt/os out/mnt/systemos out/devtools-24B156/root out/gpu-24B156/root out/audio-24B156/root
   ```

5. **The kernel, the payload and UniXNU's package.** First copy the phone's own GPU firmware and sensor registry into
   `out/firmware` (git-ignored; it is Samsung's and Qualcomm's, and holds your phone's sensor calibration, so never commit
   it). The kernel build packs them in, and without them it still succeeds but gives a kernel with no GPU and no light
   sensor. With Lineage booted and Developer options → Rooted debugging on:

   ```bash
   ANDROID_SERIAL=<your S9+'s serial from adb devices> install/pull-firmware.sh
   ```

   It ends with `adb unroot`, and should report 7 `a630_*` files and about 123 sensor files. It also writes the camera sensors'
   register lists to `out/cam`, which only the camera test entry (`xnu-ios27-cam`) uses. Then:

   ```bash
   cd ../UniXNU
   ./unixnu defconfig star2qlte-ios27_defconfig --os ios-27.2.1-24B156     # once: the board's iOS 27 configuration
   # once: the arm64e RELEASE reference kernel the prelink matches Apple's kexts against (profiles/os/ios-27.2.1-24B156-ref)
   ./unixnu defconfig star2qlte-ios27_defconfig --os ios-27.2.1-24B156-ref
   XNU_KERNEL_CHAINED_FIXUPS=1 ./unixnu build kernel --os ios-27.2.1-24B156-ref --skip-prelink
   REF=out/star2qlte/ios-27.2.1-24B156-ref/star2qlte-ios27/tree REAL=out/star2qlte/ios-27.2.1-24B156/star2qlte-ios27/tree
   #   (its own XNU link stops at "test -f $LEGACY_DISPLAY_ARCHIVE": expected, since the reference needs only the helper
   #   archives, corecrypto, libpthread, ArmDTPlatform and ArmCpu, which are built before it)
   (cd $REF && XNU_KERNEL_CHAINED_FIXUPS=1 python3 scripts/build-fileset-release-reference.py --tree . --lto)
   mkdir -p $REAL/build/xnu && cp -Rf $REF/build/xnu/fileset-reference $REAL/build/xnu/
   XNU_KERNEL_CHAINED_FIXUPS=1 ./unixnu build kernel --os ios-27.2.1-24B156
   ./unixnu build payload --os ios-27.2.1-24B156 --trust-cache ../unixnu-s9plus/out/audio-24B156/owner-trust.bundle
   ./unixnu build package --os ios-27.2.1-24B156
   cd ../unixnu-s9plus && ./build.sh     # S9Log.efi and DarwinBoot.efi
   ```

   Keep this order: `build.sh` needs the EDK2 sources that `build package` fetches.

   Checked twice in a fresh clone of both repositories with that day's uncommitted changes added, with the OS images and the
   phone's firmware already on the Mac. On 2026-12-19 steps 3 to 5 built to the end, in about 20 minutes on a 10-core Mac. On
   2026-12-21 step 5 was built again (7 minutes; the trust bundle was copied in, not rebuilt) and **that clone's own kernel,
   payload and loader booted on the phone**: iOS came up, Settings scrolled at 19-33 frames/s and the home screen at 30, with
   no panic. The iOS partitions held the files written earlier from the original tree, so writing #30 from a clone's build is
   the part not yet tried.
   On **2026-12-22** step 5 was done once more in a new clone with that day's changes (7 minutes; the trust bundle was copied in), and
   that build booted too: Settings opened, the panel slept and woke twice, and touch started in Samsung's mode.

   On **2026-12-23** steps 3 to 5 were all done in a new clone with that day's changes, in about 22 minutes: the userland tools came out byte for byte
   the same as this phone's, and the GPU plugin built to the same size. Its kernel, payload and loader booted (the payload was made again with
   the trust bundle of the GPU files already on #30): apps opened, Calendar turned to landscape, Wi-Fi joined, no panic. Two "linker command failed" lines are normal in this step: one in each kernel's first pass.

   On **2026-12-26 the whole guide from section 4 on was followed in a fresh clone of the committed source, and the phone's old iOS was replaced by what it built:** 23 minutes for steps
   3 to 5, 2 for the image, 6 to write it. Only the 11 GB from Apple (step 1) and sections 2 and 3, which this phone already had, weren't done again. iOS came up at the
   first start with 49 apps and no Setup screens; Settings, Calculator, Maps, Calendar, Safari and Camera opened. Three faults turned up in the scripts (the debug shell's key was looked for in another folder,
   `--reboot` lost the later menu entries, and `p30-put.sh` needed a hash file that step 1 doesn't make); all three are fixed.

   On **2026-12-27** the committed source with the sound work (`7fd7cac`) was built in a new clone: the sound plug-in, the code ranges and step 5, in 11 minutes, with the tools and GPU files of step 3 copied in. The same day `install/make-p30.sh` made an image from the main folder's builds in about a minute, and its 10 files under `ngpu` (the sound plug-in and the GPU files) are the same as on the owner's phone. That image was then written over the phone's iOS with step 5's script and started (run fresh8, entry `xnu-ios27-cam`): iOS came up at the first start with 49 apps, and section 10 needed no extra step. The kernel, payload and image came from the main folder, not from that clone.
   The plug-in and the ranges came out byte for byte the same as the phone's. The clone's own kernel and payload weren't booted.

   On **2027-01-01** the published repository itself (`fc3f9e6`) was built from section 1 to step 1 of section 5, in about 25 minutes, with everything the scripts fetch taken from copies already on the Mac: `get-unixnu.sh`
   gave the same UniXNU as the owner's; the tools and the sound plug-in came out byte for byte as on the owner's phone; the kernel has the same 89,702 symbols and differs in paths and date only. All the sources
   the scripts fetch for UniXNU, the debug shell and Apple's IPSW were still online. Nothing of it was written to a phone or booted.
   U-Boot (section 2) was built from it too, the same day: byte for byte the owner's image, except for the version text and build date. UEFI was built on Linux the same day (section 2).

   `build package` now and then stopped with `VfrLexer.cpp: error: redefinition of 'act2'`: EDK2's own makefile has a race. The
   build now repeats that step with one job; if you see it with an older copy, run the command again.

   Don't use `--dry-run`: it rebuilds without the trust bundle. If a failed compile leaves the libpthread step short of
   `vm_map.o` symbols, rebuild that object and run the kernel step again.

## 5. Write iOS to the phone

1. **Build #30's image** (System, Data and User volumes, the debug shell, the GPU plugin and the apps) on the Mac:

   ```bash
   install/make-p30.sh out/root-image/unixnu-os.img out/mnt/os out/p30
   ```

   It chains the steps this phone's #30 went through one boot at a time (`docs/ios26-27.md` M4, "A Data volume in #30's
   container", and G5, "56 apps"). Set `P30_BLOCKS=` to your #30's size in 4 KiB blocks if it isn't 5831903. Checked on the
   Mac 2026-12-12: the image builds (23.9 GB; System 8.7 GB, Data 0.8 GB with the shell, the plugin and 50 staged apps, an
   empty User volume with Setup marked done, 13.6 GB free). **Booted on this phone 2026-12-12/13** (`m4-ios27-fresh2`,
   `fresh3`): written whole to #30, the first boot installed 57 apps in about 6 minutes with no Setup screens, and Settings,
   Maps, Calendar, Clock, Notes and Safari opened. Without the User volume's Setup preferences (`fresh1`), iOS shows Setup's
   language picker, which this port can't get past.

   No `sudo`: every file on Data then belongs to uid 501, as on every image that has been booted. An image made with `sudo`, which keeps Apple's owners, hasn't been tried.

2. **Write #30 and #31** from Lineage (Developer options > Rooted debugging on). `install/p30-put.sh` writes a whole partition through a small RAM disk, not
   through `/data`, and checks it by hash. **This erases whatever iOS holds on the phone.** If you already have an iOS there, the first command keeps a copy (24 GB), and writing that copy
   back brings it back as it was:

   ```bash
   export ANDROID_SERIAL=<your S9+'s serial from adb devices>
   install/p30-put.sh backup out/p30-backup/p30-before.img              # only if #30 already has an iOS you want to keep
   install/p30-put.sh write out/p30/p30.img                             # #30: about 6 minutes
   PART=31 install/p30-put.sh write out/root-image/unixnu-systemos.img  # #31: 6 GB; skipped if it is already there
   ```

   Checked 2026-12-26: #30 written this way from a fresh clone's image, and started. #31 already held the right image, so the script's own write of #31 hasn't run.
3. **The card.** With Lineage up:

   ```bash
   CODE_RANGES=$PWD/out/audio-24B156/S9CodeRanges-24B156-audio.bin ENTRY=xnu-ios27-user ./card.sh
   ```

   That copies UniXNU, DarwinBoot, the kernel, its ADT with the code ranges, and `card/EFI/UniXNU/unixnu.toml` to the card's
   ESP. To boot iOS without picking it each time, make it the default in `card/EFI/UniXNU/unixnu.toml` (`default =
   "xnu-ios27-user"`) and rEFInd's (`uefi-s9plus/card.sh default S9Log`).

### The clock

The S9+'s RTC counts seconds since an arbitrary start, so iOS needs an offset. In Lineage: `echo $(( $(date +%s) -
$(cat /sys/class/rtc/rtc0/since_epoch) ))`. Put it in the entry's `s9rtc=` argument. It stays right until the battery is
completely flat.

## 6. Boot it

1. Restart Lineage holding **Volume Down** until Samsung's warning screen changes: U-Boot's menu.
2. Pick **`uefi-debug`** (Volume keys move, Power picks).
3. rEFInd counts down 3 s to S9Diag, which only writes a report and restarts the phone: press a volume key to stop it, then pick **`EFI\UniXNU\S9Log.efi`**.
4. UniXNU's menu waits 8 s, then boots its default. Pick **`xnu-ios27-user`**.

The first boot runs iOS's data migration, which installs the apps over about 6 minutes; an app opened before then is refused.
Swipe up to unlock: there's no passcode. A fresh install hasn't paired with a computer, so the first time the phone is on USB
it asks "Trust This Computer?". That is your choice: `dev-ssh.sh` works either way; Finder and the `idevice…` tools need Trust. The clock starts in Pacific time: set yours
in Settings > General > Date & Time.

**If the Mac asks to update or restore the iPhone, choose Cancel or Not Now.** The phone presents itself over USB as a normal iPhone, so macOS treats it as
one, but it isn't one Apple's restore can handle. Never choose Restore or Update; what that does to this phone hasn't been tried. `dev-ssh.sh`
doesn't need the Finder.

**Back to Android:** hold Power and Volume Down for about 7 s. The phone resets and U-Boot boots Lineage.

**From the Mac:** once the phone is on USB, `./dev-ssh.sh` is a root shell (iproxy on port 2222), `./dev-ssh.sh --end` ends
the boot (the phone resets into Lineage about 30 s later), and `./dev-ssh.sh --reboot <entry>` boots another entry.

## 7. Wi-Fi (optional)

The Wi-Fi firmware comes from Lineage's vendor partition. `install/pull-firmware.sh` (step 4) lays it out in `out/wifi/fw-put`, and
`install/make-p30.sh` (step 5) puts it on #30 as `/private/var/s9dev/firmware`, so a fresh install has it from the first boot. Boot `xnu-ios27-user`: iOS's own Wi-Fi service then finds the radio, and you join from Settings > Wi-Fi,
typing the password on the phone.

- It joins WPA2 and open networks. WPA3-only networks can't work: this firmware has no WPA3.
- If typing is very slow while the phone has no network, #30 was made before 2026-12-26: a settings record was missing and the keyboard looped. `experiments/keyboard/dictation-status.sh check`
  tells, `fix` adds it (then restart the phone). Newer images have it.
- The empty strip under the password keyboard is iOS's own: the emoji and microphone keys sit there and are hidden for passwords.
- If the touchscreen misses your fingers, tap the password field and run `./type-on-phone.sh` in a terminal: it types what you enter on the Mac's
  keyboard, without showing or saving it.
- If Settings has no Wi-Fi row, iOS cached "no Wi-Fi" from a boot before the radio's driver was in the kernel.
  `HANDOFF-ios27-usable.md` ("mg1/mg2") says how to have that one cache file rebuilt.

## 8. Web pages

Safari needs three things that this port has to provide:

1. **WebKit's helper programs must be reachable** under `/System/Cryptexes/OS`. The kernel mounts them, and `install/make-p30.sh` makes the two
   empty folders it needs (checked on a fresh install, 2026-12-26: the helpers start).
2. **iOS's app database must list them.** If iOS first ran without those folders, the list has to be rebuilt once: see `lsreset` in
   `HANDOFF-ios27-usable.md`, item 4. A fresh install doesn't need it. Loading a page from the internet hasn't been checked on one yet.
3. **iOS must be allowed to start them.** They aren't in a real cryptex here, so AMFI's launch constraints refuse them. **`xnu-ios27-user`
   passes `exec-waive=@@`, which relaxes that check** for WebContent, Networking and GPU: iOS still checks that they are Apple's own files,
   but not where or how they are started. To keep the check, change `@@` to `@` in `card/EFI/UniXNU/unixnu.toml`; Safari then can't load pages.

## 9. The camera (optional, a test entry)

Nothing more to install: step 4 builds the camera program (`s9cam`, one of the tools), step 5 puts it on #30, and `install/pull-firmware.sh` made the sensors' register lists
(`out/cam/imx345.h`, `imx320.h`, `s5k3m3.h`) that the kernel build packs in. The kernel must have been built after that script ran.

1. In UniXNU's menu pick **`xnu-ios27-cam`** in place of `xnu-ios27-user`. It is the everyday entry with the camera switched on.
2. Open Camera. All three lenses work, with photos (1920x1080), videos (1280x720, with sound), panoramas, time-lapses and the flash button.
   Zoom is the port's own while the file `/private/var/s9dev/cam-zoom` is there (step 5 makes it): the telephoto from 2x on. A file `cam-notele` beside it keeps to the main lens. Restart iOS after changing either.
3. To leave Camera, swipe up twice from the edge that is the bottom as you hold the phone.

To test without photographing anything, make the file `/private/var/s9dev/cam-bars` (`./dev-ssh.sh "touch /private/var/s9dev/cam-bars"`) *before* Camera opens: the sensor then sends colour bars.
Remove it afterwards. With Camera already open the file does nothing, and a photo shows the real scene.

Checked on a fresh install (2026-12-26) with the colour bars: the rear camera and its stabiliser start. No photo has been taken on one yet, and the telephoto, panorama, time-lapse and the zoom without a pause are newer than that check.

## 10. Sound, vibration and the microphone

Step 4 builds the sound plug-in and step 5 puts it on #30 (`/private/var/ngpu/hal`). `s9adsp=5` in the entry's arguments switches both on: `xnu-ios27-user` and `xnu-ios27-cam` have it.

**One of iOS's checks is relaxed for this.** iOS's sound service, `audiomxd`, runs in a sandbox that opens only Apple's own drivers. The kernel makes one exception: `audiomxd` may
open this port's driver, S9Audio, which takes samples for the speakers and the motor, gives the microphone's, and does nothing else, and which turns every other process away. The rest of its sandbox, and every other app's, stays
as it is. The exception exists only with `s9adsp=5`. If you don't want it, take that word out of the entry in `card/EFI/UniXNU/unixnu.toml` before you
run `card.sh`: iOS is then silent.

- `s9motor=0` leaves the vibration motor alone.
- The microphone is on only while iOS's sound service reads it, and the driver switches it off half a second after the last read. iOS's own permission question stays in front of every app. If recordings are too
  quiet or too loud, `./dev-ssh.sh '/private/var/s9dev/bin/s9sysctl -w debug.s9micgain=26'` sets its gain (0 to 40 dB, 20 by default) from the next recording until the phone restarts.
- **A Data volume that first started without the haptics entry in the device tree** (any install from before 2026-12-26) needs MobileGestalt's cache reset once, or iOS goes on saying it has no haptics
  (HANDOFF-ios27-usable.md, mg2). A fresh install needs nothing.
- To test without iOS: `./dev-ssh.sh '/private/var/s9dev/bin/s9sysctl -w debug.s9beep=3'` plays three beeps, `debug.s9buzz=60` buzzes for 60 ms.
- With the screen off the phone draws about 150 mA with sound on, as without it.
- Some apps that schedule sounds may be off in time: iOS's sound code assumes Apple's 24 MHz counter, and only the parts playback needs are corrected (`board.toml`, `text_fixups`).

What iOS wants of such a plug-in, and that it plays haptics as sound, comes from the HakiOS project ([danstronics/ios27-s9plus-exynos](https://github.com/danstronics/ios27-s9plus-exynos) and Scion's kernel, MIT).
Checked on a phone installed from scratch (2026-12-27): the plug-in loaded at the first start, and sound, vibration and recording work (the owner). The log has two recordings, 27 s in all, with no errors.

## Where to go next

- `HANDOFF-ios27-usable.md`: the short state of the port and the open problems, in order.
- `docs/ios26-27.md`: the whole history, including every test boot.
- `README.md` in this folder: how the port is put together, and booting by hand.
- `../AGENTS.md`: the rules for working on this phone.
