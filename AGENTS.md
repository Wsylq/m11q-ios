# m11q device repository agent guide

This repository owns the Samsung Galaxy M11 (SM-M115F, `m11q`) device
configuration for UniXNU: DTS, defconfig, porting record, local msm8953 SoC
layer, GICv2 ArmCpu source and the paired packaging preflight.

The firmware lives in `Wsylq/uefi-m11q`; UniXNU core lives in `UniXNU/UniXNU`
pinned at `b936519575e532872ad86456657bcb9f9915df`.

## Safety rules

- Never write, format or repartition the physical microSD (`mmcblk1*`).
- Never write EFS/sec_efs or recovery-critical partitions.
- Samsung ABL has no fastboot. Any hardware test requires a verified backup of
  the `boot` partition and a restore path through Odin/TWRP first.
- Do not claim hardware boot, device verification or complete drivers without
  serial logs from the phone.

## Rules

- Keep `dts/m11q.dts` and `soc/msm8953/dts/msm8953.dtsi` aligned with live
  values; the XPU hole `0x84a00000..0x8eefffff` must never be mapped.
- Keep the DTS to exactly one enabled `/memory` node with one contiguous range.
- `drivers/ArmCpu/ArmCpu.cpp` is the GICv2 driver resolved for `ArmCpu`;
  secondary CPUs require kernel boot arg `smp=1`.
- Do not copy another board's `Binaries/` or vendor drivers into `uefi-m11q`.
- Keep `porting.toml` evidence references pointed at files that exist, and
  update it when status changes.
- Commit without AI attribution; never use destructive git commands.

## Checks

```sh
python3 -m py_compile scripts/build-m11q-dtb.py
bash -n scripts/check-m11q.sh
python3 ../UniXNU/scripts/porting-record.py check --device .
```

Full host checks need a macOS/Linux environment with `dtc` and a UniXNU
checkout; CI runs the package workflow.
