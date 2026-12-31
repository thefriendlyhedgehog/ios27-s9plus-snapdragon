# iOS 27 on the Galaxy S9+ (Snapdragon, SM-G965U1)

This project boots **iOS 27.2.1 (24B156)** on a Snapdragon Galaxy S9+, with Android (LineageOS) beside it. It builds on [UniXNU](https://github.com/UniXNU/UniXNU).

**Start with [the install guide](unixnu-s9plus/INSTALL.md).** Its first table says what works and what doesn't.

> This is a research port, not a finished phone. You need an unlocked bootloader and must know how to recover the phone yourself. Installing it repartitions the phone's storage, and mistakes can
> cost you your data or the phone. Use it at your own risk; there is no warranty.

**Works:** the home screen and Apple's own apps, touch, GPU drawing, Wi-Fi (WPA2), Safari, sound, vibration, the main microphone, charging, motion sensors, automatic brightness.
The rear, telephoto and front cameras work in a test entry, with photos, videos, panoramas and time-lapses. Portrait and slow motion aren't offered: the port can't do them.

**Doesn't work:** signing in to an Apple Account, dictation, calls and mobile data, GPS, Live Photos, wired headphones, WPA3-only networks. Don't expect apps from the App Store.

## What is here

| Folder | What |
|---|---|
| `unixnu-s9plus/` | The iOS port: install guide, drivers, kernel patches, scripts, and the changes to UniXNU (`unixnu-patches/`) |
| `uboot-s9plus/` | U-Boot as the phone's bootloader |
| `uefi-s9plus/` | The UEFI firmware (Mu-Silicium) that starts UniXNU |
| `linux-s9plus/` | Patches for the Linux device tree the UEFI image carries, and one firmware tool |

The long notes in `unixnu-s9plus/` (`HANDOFF*.md`, `docs/`) are the working log. They record what was tried, including what failed, and some name files or folders that aren't in this repository.

## Apple's, Samsung's and Qualcomm's files

None are included, and none may be added. The build downloads iOS from Apple's own server, and firmware is copied from your own phone. What you build from them stays with you: don't share built images.
The project isn't connected with or approved by Apple, Samsung or Qualcomm.

## Licences

The project's own code is under BSD-2-Clause-Patent ([LICENSE](LICENSE)). Parts from other projects keep their own licences: see [LICENSES.md](LICENSES.md).
