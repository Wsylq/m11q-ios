# MSM8953 / SDM450 shared SoC support

Local shared controller layer for the Qualcomm MSM8953/SDM450 (8x Cortex-A53)
family. Values were taken from the live Samsung Galaxy M11 (SM-M115F, m11q)
device tree:

- `dts/msm8953.dtsi`: CPU list, PSCI, architected timer, GICv2 (GIC-400 /
  qcom,msm-qgic2), eMMC `sdhci@7824900` and debug UART `serial@78af000`.
- `configs/msm8953.config`: empty placeholder fragment.
- `patches/xnu/series`: empty placeholder series.

No public vendor kernel repository is pinned yet. The board DTS owns DRAM,
reservations and product identity.
