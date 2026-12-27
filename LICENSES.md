# Licences

**This project's own code is under BSD-2-Clause-Patent, the same licence as UniXNU** (the owner's choice, 2026-12-27). The text is in [LICENSE](LICENSE). It covers everything here that no other line of this page
or a file's own header gives another licence.

These parts come from, or are based on, other projects and keep their licences. The texts are in `LICENSES/`.

| Path | Comes from | Licence |
|---|---|---|
| `uboot-s9plus/patches/`, `uboot-s9plus/*.dts` | U-Boot | GPL-2.0-or-later, as each file's header says |
| `uefi-s9plus/star2qltePkg/` | Mu-Silicium's `starqltechnPkg` | BSD-2-Clause-Patent |
| `uefi-s9plus/star2qltePkg/AcpiTables/` | Silicium-ACPI, Mu-Silicium's LG V35 tables, Renegade (edk2-msm) | as those projects |
| `uefi-s9plus/star2qltePkg/FdtBlob/` | Linux `d135ab453a74` plus `linux-s9plus/patches/` (its source) | GPL-2.0 |
| `linux-s9plus/patches/` | Linux | GPL-2.0 |
| `unixnu-s9plus/UniXNU-star2qlte/`, `UniXNU-sdm845-common/` | UniXNU's templates and its `sheng` board | BSD-2-Clause-Patent, unless a file's header says otherwise |
| `unixnu-s9plus/UniXNU-star2qlte/package/QcomQmpUsb3Sdm845.h` | the phone's Lineage kernel device tree (USB register values) | GPL-2.0-only |
| patches to Apple's XNU (`patches/xnu*/`) | Apple's XNU | APSL-2.0 |
| `unixnu-s9plus/unixnu-patches/` | UniXNU and its drivers; Mesa (`patches/mesa/` inside) | as the project each one patches: BSD-2-Clause-Patent or MIT; Mesa MIT |
| parts of `board.toml`'s `text_fixups` and `package/s9audio/` | HakiOS, from Scion and danstronics' Exynos S9+ port | MIT and MIT-0 (`LICENSES/HakiOS.txt`, `MIT-0.txt`) |
| `scripts/build-devroot-ios.py` | follows jprx/darwin-vm | MIT |

A kernel built from this mixes GPL-2.0-only and APSL-2.0 code. Building it for yourself is fine; those licences don't allow handing out the built kernel, so don't.
