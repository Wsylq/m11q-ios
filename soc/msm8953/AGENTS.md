# msm8953 SoC layer agent notes

- Keep `dts/msm8953.dtsi` hardware-only: CPU topology, PSCI, timer, GICv2 and
  shared MSM8953 peripherals. Board memory, reserved regions and identity
  belong in the board DTS (`dts/m11q.dts`).
- The live m11q GIC node has compatible `"qcom,msm-qgic2"`; the extra
  `"arm,gic-400"` string is required by the GICv2 matcher in `ArmCpu.cpp`.
- Do not add the TZ/XPU hole `0x84a00000..0x8eefffff` as a normal memory bank.
- Validate the DTS with `dtc` and `make-adt.py` before claiming changes.
