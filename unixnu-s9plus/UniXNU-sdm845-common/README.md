# UniXNU-sdm845-common

Shared Qualcomm SDM845 (Snapdragon 845) support for UniXNU. The first board is the Galaxy S9+ (`UniXNU-star2qlte`).

| Path | Contents |
|---|---|
| `soc.toml` | SoC profile; selects `ArmCpu` and `ArmDTPlatform` |
| `dts/sdm845.dtsi` | CPUs, PSCI, GICv3, UFS host and PHY, Adreno 630, GMU, the GPU's SMMUv2 and the apps MMU-500, from mainline Linux 7.3's `sdm845.dtsi` |
| `configs/sdm845.config` | Kernel options; nothing SoC-specific is enabled yet |
| `patches/xnu/series` | `native-smp-secondary.patch` (eight cores, numbered in MPIDR Affinity1, as on SM8550) and `sheng-platform-power.patch` |

`sheng-platform-power.patch` comes unchanged from `UniXNU-sm8550-common`. It only adds a call guarded by `XNU_SHENG_PMGR`, which SDM845 doesn't enable, but UniXNU's `zzz-boot-progress.patch` patches that call and doesn't apply without it.

SDM845 differs from SM8550 in ways that matter for the components:

- GICv3 here is a GIC-500 with 3 interrupt cells and a redistributor stride of `0x20000`. SM8550's is a GIC-700 with 4 cells and `0x40000`.
- The GPU's SMMU is Qualcomm's SMMUv2 (`#iommu-cells = <1>`), not an MMU-500.
- UFS is a 2.x host with its PHY at `0x1d87000`, not 4.x with its PHY at `0x1d80000`.
- Adreno 630 is a6xx; `Adreno740` is a7xx.

No native UFS, Adreno or SMMU driver exists for this SoC yet.
