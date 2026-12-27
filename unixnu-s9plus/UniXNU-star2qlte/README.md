# UniXNU-star2qlte

UniXNU device repository for the Samsung Galaxy S9+ (Snapdragon 845, `star2qlte`). The SoC repository is `UniXNU-sdm845-common`, next to this one. The plan, hardware comparison and order of work are in `../README.md`.

Status: milestone 0 (repositories and a kernel build, no phone).

| Path | Contents |
|---|---|
| `board.toml` | Board, OS profile (`ipados-17.7.11-21H461`), components, firmware and payload settings |
| `feeds.toml` | The SoC source, as a local path |
| `configs/star2qlte_defconfig` | Kernel options: the template's, nothing native yet |
| `dts/star2qlte.dts` | RAM (`0x80000000`–`0x1FD5BFFFF`, as `uefi-s9plus` hands it out) and every region the mainline DT reserves |
| `porting.toml` | UniXNU's porting record; every area still `planned` |

Build from the UniXNU checkout (`S9+/UniXNU`, ignored by git):

```sh
./unixnu defconfig star2qlte_defconfig -D ../unixnu-s9plus/UniXNU-star2qlte
./unixnu fetch -D ../unixnu-s9plus/UniXNU-star2qlte
./unixnu status -D ../unixnu-s9plus/UniXNU-star2qlte
./unixnu build kernel -D ../unixnu-s9plus/UniXNU-star2qlte
python3 scripts/porting-record.py check --device ../unixnu-s9plus/UniXNU-star2qlte
```

The host needs Xcode (with the iPhoneOS SDK) and Homebrew's `llvm`, `lld`, `mtools`, `dtc`, `cmake` and `ninja`.
