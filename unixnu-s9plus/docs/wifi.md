# Wi-Fi for iPadOS under UniXNU: the route (2026-11-21)

The goal is a root shell over Wi-Fi (`dev-ssh.sh` with no cable), so debug runs and battery tests can run with the cable out.

## The hardware

- **The radio:** a Murata module with a Broadcom BCM4361 (PCIe `14e4:441f`, a BCM4347-class chip, RAM at 0x170000) on SDM845's PCIe0. Linux runs it with `brcmfmac` and Samsung's firmware, NVRAM and CLM blob (root `README.md`, "Wi-Fi"; patches `0005`, `0006`).
- **The pins:** WL_REG_ON is TLMM 99 (Samsung waits 200 ms after it), PERST# 35, CLKREQ# 36, WAKE# 37. Pins 35–37 are in TLMM's SOUTH tile and 99 in NORTH (`pinctrl-sdm845.c`).
- **The firmware:** "version 13.50.31 (B2 Network/rsdb)". It has **no in-firmware supplicant** (`sup_wpa` answers -52) and no SAE. So WPA2-PSK only, and the 4-way handshake has to run on the host.
- **PCIe0, from Lineage's live DT** (`qcom,pcie@0x1c00000`, `qcom,pci-msm`, read 2026-11-21; a copy is in `out/wifi/`, git-ignored):
  - reg: parf 0x1c00000, phy 0x1c06000, dm_core (DBI) 0x60000000, elbi 0x60000f20, conf 0x60100000, io 0x60200000, bars 0x60300000 (13 MiB);
  - the QMP v3 PHY's init: `qcom,phy-sequence`, 88 writes, all with no delay (now in `Sdm845Wifi.cpp`), status at 0x974 bit 6;
  - rails: vreg-0.9 (L1A, 0.88 V) and vreg-1.8 (L26A, 1.2 V), the UFS PHY's rails, so they are already on, plus CX;
  - SMMU: SID base 0x1c10 (`iommu-map` rid 0 → 0x1c10);
  - MSI: through the GIC's SETSPI (`qcom,msi-gicm-addr` 0x17a00040, base SPI 0x2c0);
  - bus vote: master 45 → slave 512 (PCIe to EBI).
  - `qcom,phy-sequence-override` (`0x10 0 0`, `0x9d8 0xcc 0`) is Samsung's and isn't applied.

## Does UniXNU bring up PCIe0? No.

Nothing in our tree, in upstream UniXNU's drivers, or in `uefi-s9plus` touches SDM845 PCIe; the S9's Mu-Silicium package has no PCIe DXE. U-Boot's `pcie_dw_qcom` lists `qcom,pcie-sdm845` without ops, and its QMP PCIe PHY has no SDM845 tables. So the root complex is ours to bring up, as sheng (SM8550) did in `WifiProbe.cpp`. **`Sdm845Wifi.cpp` (`s9wifi=1..3`, entry `xnu-wifi`) is that first step**; see "Runs" below.

## The three routes

### (a) Apple's AppleBCMWLANCore on the BCM4361: not realistic

- AppleBCMWLANCore drives Apple's own Broadcom parts (iPad7,1 has a BCM4355-class chip) with Apple-built firmware. It speaks its own variant of the PCIe IPC and expects Apple's chip IDs, OTP and NVRAM layout, Apple-only iovars, and its boot data from the ADT.
- Samsung's firmware is a stock `bcmdhd` build. Matching the two means rewriting or emulating one side of a large closed protocol, with no source.
- No UniXNU port has tried. The community ports with working Wi-Fi went another way (b/c below).

### (c) What upstream did: Linux's Wi-Fi stack inside XNU (sheng, iPadOS 27)

- `UniXNU/Ath12kWifi` (upstream `docs/drivers/ath12k-wifi.md`, `docs/porting/network.md`; sheng's `package/WifiProbe.cpp`, `WifiNet.cpp`, in `unixnu-ref/sheng`) runs Linux v7.0.14's ath12k, mac80211 and cfg80211 in the kernel through a Linux shim (`include/nw_abi.h`: `lx_platform` for time, allocation, DMA and `fw_get`; `nw_board` for BAR, config space and MSI).
- A control broker (`org.unixnu.wifi.control`) and wpa_supplicant 2.12, signed into the trust cache, do the SME and the 4-way handshake.
- `WifiNet.cpp` gives wifid an `en0` and Apple80211, against 24A446's request layouts.
- The board side alone is ~2800 lines (PCIe0 bring-up, RPMh rails, MSI, a 128 MiB SMMU window). It's WPA2-PSK, DHCP and web pages at ~12/24 Mbit/s.
- **For us:** brcmfmac is FullMAC and needs cfg80211 only, which the shim has. But the shim, the broker and WifiNet are built for SM8550 and iPadOS 27 (arm64e, the 24A446 Apple80211 ABI). Our kernel is xnu-10063 for 21H461, arm64. Porting the shim and brcmfmac's ~25k lines onto it, then WifiNet's Apple80211 to 21H461, is the most complete route (Settings would show Wi-Fi), and the longest. Ath12kWifi's source isn't checked out here (sheng's submodule is empty in `unixnu-ref`).

### (b) Our own lean driver: recommended

A native `Sdm845Wifi` driver in the house style (like `Sdm845Dwc3`, `Sdm845Battery`), with no Linux shim and no wifid:

1. **PCIe0** and the firmware (done, see "Runs"), then the chip's backplane through BAR0's window, and firmware download into TCM through BAR2. This follows `brcmfmac` `chip.c` (EROM scan, the ARM CR4 core reset, RAM size) and `pcie.c` (`brcmf_pcie_download_fw_nvram`, the shared-area handshake). The firmware, NVRAM and CLM go on #32 under `s9dev/` (`data-put.sh`). NVRAM is stripped to brcmfmac's binary form on the Mac first. The kernel reads them with VFS once Data is mounted.
2. **msgbuf:** the five common rings (H2D control and RX post, D2H control complete, TX complete and RX complete) in DMA memory; ring indices in TCM or host memory; FWIL ioctls (`WLC_*`, iovars) over the control ring; firmware events; `escan`, logging the result count only. DMA needs PCIe0's SMMU stream (SID 0x1c10; an identity bank as `Sdm845Dwc3` built for USB), and possibly the PCIe→DDR bus vote. Interrupts can start as polling (the mailbox doorbell), with MSI through the GIC's SETSPI later.
3. **Data path and association:** flow rings for TX; an `ifnet` (`kpi_interface`, IFT_ETHER, `en1`-style, no Apple80211) that iOS's BSD stack routes through; `WLC_SET_SSID`/`join` with `wsec`/`wpa_auth` for WPA2-PSK; the EAPOL 4-way handshake in the driver. That is PMK from the config (PBKDF2 on the Mac, so no passphrase on the phone), PTK by PRF-SHA1, MIC by HMAC-SHA1, GTK by AES key unwrap, and the keys set with `wsec_key`. Group rekey too. The network name and the PMK come from a file on #32's Data volume (`/private/var/s9dev/etc/wifi.conf`, mode 600), placed by the owner, never in git.
4. **DHCP and the shell:** a small DHCP client in the devroot (busybox `udhcpc` or ~300 lines of our own) sets `en1`'s address and the default route. Then dropbear listens on the Wi-Fi address too, keys only (`-s`, as now), and `dev-ssh.sh` gets a Wi-Fi mode that skips `iproxy` (done: `--save-wifi`, then `WIFI=1`).

Why (b): it reuses only what this kernel already has (IOKit, kpi_interface, corecrypto-style hashes), stays arm64 and xnu-10063, and needs no wifid, no Apple80211 ABI work and no new launchd jobs. It gives up Settings integration, which a debug shell doesn't need. The driver can be grown into (c)'s Apple80211 front later if Settings is ever wanted.

## Size of each milestone

| Milestone | Route (b) work | Estimate |
|---|---|---|
| 1. Chip enumerated, firmware loaded | PCIe0 link, backplane, CR4 reset, TCM download, NVRAM, shared area | **done** (`wifi4`, 2026-11-21) |
| 2. A scan with counts | DMA (SMMU stream), msgbuf rings, FWIL, events, escan | **done** (`wifi6`, 2026-11-21; no bus vote needed) |
| 3. Association and DHCP | flow rings, ifnet, the 4-way handshake and keys, DHCP | **done** (`join2`, 2026-11-21) |
| 4. `dev-ssh.sh` over Wi-Fi | dropbear on the address (`s9devd`), `dev-ssh.sh WIFI=1` | **done** (`join3`, 2026-11-21) |

Milestones 2 and 3 turned out much smaller than estimated: DMA worked once PCIe0's stream (0x1c11) had an identity bank, and the handshake and DHCP fit in the driver (step 4's DHCP is in the kernel, not the devroot, and the interface is `s9wl0`).

## Runs

- `wifi1` (2026-11-21, `xnu-wifi`, `s9wifi=3`): PCIe0 links at Gen 1 x1 12 ms after the LTSSM enable. The endpoint is `14e4:441f`, with BAR0 32 KiB and BAR2 4 MiB, and ChipCommon reads chip 0x4361 rev 5. No panic. Details are in HANDOFF's "Wi-Fi".
- `wifi2`, `wifi3` (`s9wifi=4`): the EROM parse found no cores, then cores but no wrappers (the slave type is bits 7:6, not 11:8).
- `wifi4`: Samsung's firmware runs. It was downloaded through BAR2 in 164 ms, and the shared area came up 153 ms after the CR4 was released (msgbuf protocol 7). The console reads "wl0: Broadcom BCM4361 802.11 Wireless Controller 13.50.31 (B2 Network/rsdb)". **Milestone 1 is done.**
- `wifi5` (`s9wifi=5`): the DMA buffers were Device memory (`kIOMapInhibitCache`), and `bzero` faulted ("Unaligned kernel data abort").
- `wifi6`: with Normal non-cacheable buffers, msgbuf works. `ver`, the CLM load, `WLC_UP` and an escan v1 ran: **6 networks (3 on 2.4 GHz, 3 on 5 GHz, 2 hidden) in 2.2 s**. **Milestone 2 is done.**
- `join1` (`s9wifi=6`): the join worked, but the experiment called `ifconfig` and `awk`, which this iOS shell doesn't have. The kernel now writes the lease's address to `/private/var/s9dev/run/wifi.addr` (mode 600, never logged).
- `join2`: link up 2.3 s after `WLC_SET_SSID`, the 4-way handshake done in the driver (both keys installed), a DHCP lease in 201 ms, `s9wl0` up, and **ssh from the Mac over Wi-Fi as root**. **Milestone 3 is done.** The first EAPOL message 1 was missed (no flow ring yet); the AP's retry worked.
- `join3`: `s9devd` now keeps a second dropbear on the lease's address (`wifi_watch`), and `dev-ssh.sh --save-wifi` (over USB) then `WIFI=1 ./dev-ssh.sh` logs in over Wi-Fi as root. **Milestone 4 is done** (tested with the cable in; the shell no longer needs it, `timed-run.sh` still does).
