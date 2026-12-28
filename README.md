# UniXNU-m11q

Samsung Galaxy M11 (SM-M115F, `m11q`), Qualcomm SDM450 / MSM8953, 8x Cortex-A53
(ARMv8.0), 4 GB RAM, 64 GB eMMC.

This is a **format 2 UniXNU device repository** for the unmodified
**iPhone X (iPhone10,3) / iOS 16.7.16 / 20H392** image. It selects the ARM64
profile, a local `msm8953` SoC layer and the `m11q_defconfig` board overrides.

> **Safety boundary:** this port must not write the physical microSD
> (`/dev/block/mmcblk1*`) at all. Samsung ABL has no fastboot, so no image is
> flashed by this repository; any later hardware test requires a backed-up
> `boot` partition and a verified restore path.

## Status

A local WSL2 Linux integrated release build (pinned UniXNU `b936519`, local
test seed) and the GitHub Actions package workflow on `macos-26` arm64
(run `52234095389`, commit `6a6ee57`) completed through `package.sh` and passed
the host checks. **No image has been booted on this phone.**

| Area | State | Notes |
| --- | --- | --- |
| Board identity, feeds, lock | Authored | `board.toml`, `feeds.toml`, `unixnu.lock`, vendored iOS 16 profile |
| SoC DTS / board DTS | Host-checked | 8x A53, GICv2, timer, eMMC, UART, reservations; `dtc` and `make-adt.py` pass |
| ArmCpu GICv2 driver | Host-compiled | `drivers/ArmCpu/ArmCpu.cpp`, `smp=1` gated; linked locally and in CI, not run on hardware |
| UEFI firmware | Built locally and in CI | vendor-free `SILICIUM_UEFI.fd` from `uefi-m11q`; five MuPatches applied |
| XNU kernel / payload | Built locally and in CI | CI `kernel.macho` 56,565,760 bytes; prelink candidate remains runtime-unqualified |
| Storage, display, input, GPU, audio, network, power | Planned | no m11q drivers selected yet |

## Live hardware values

| Item | Value |
| --- | --- |
| SoC identity | `qcom,sdm450`, `qcom,msm-id = <0x152 0x0>`, PMIC PMI632 / PM8953 |
| CPUs | 8x Cortex-A53, MPIDR `0x0..0x3` and `0x100..0x103`, PSCI 1.0 SMC |
| GIC | GICv2 at `0xb000000` (GICD) and `0xb002000` (GICC) |
| Timer | 19.2 MHz, PPIs 1/2/3/4, flags `0xff08` |
| DRAM | one contiguous see-through range `0x10000000 + 0xF0000000`; XPU hole `0x84a00000..0x8eefffff` |
| Splash | `0x90001000 + 0x013ff000` (`cont_splash_mem`) |
| eMMC | `sdhci@7824900`, IRQ 123/138, `mmcblk0` |
| UART | `serial@78af000`, IRQ 107 |
| Display | 720x1560 DSI ILI7807G; live fb0 stride 2944 |
| Touch | Ilitek TDDI on `spi3.0` (`78b7000.spi`) |
| `userdata` | GPT `0xb41800..0x747bfd7` (512B sectors) = `0x168300..0xe8f7fa` (4096B blocks) |

The live FDT was captured read-only from stock CherishOS Android 13; see
`NOTES.md` for provenance and gaps. No public SM-M115F vendor kernel source was
pinned, so `feeds.toml` carries only the local `msm8953` SoC feed.

## Layout

- `dts/m11q.dts` - board memory, reserved-memory, chosen and identity.
- `soc/msm8953/` - shared msm8953 DTSI, config fragment and empty patch series.
- `configs/m11q_defconfig` - board kernel overrides (`PAN=n`, eMMC, no GPU/display).
- `drivers/ArmCpu/ArmCpu.cpp` - device-owned GICv2 CPU driver (build input).
- `scripts/build-m11q-dtb.py` - firmware preflight DTB compiler.
- `scripts/check-m11q.sh` - offline host checks against a UniXNU checkout.
- `patches/` and `profiles/os/ios-16.7.16-20H392/` - iOS 16 profile and
  device XNU compatibility patches (clang kalloc typing, UIO alignment, APFS
  vfs lookup and XnuPrelink sparse index).
- `scripts/emit-prelink-m11q.py` - verifies the iOS 16.7.16 Libm literal pool
  and delegates to the XnuPrelink kit tool.
- `porting.toml` - 13 structured porting areas; configuration, firmware, CPU
  and packaging are `host-verified`, the remaining areas are `planned`.

## Build and checks

From a UniXNU checkout next to this repository:

```sh
scripts/check-m11q.sh
```

The package workflow runs `scripts/package.sh --os ios-16.7.16-20H392 --uefi ../uefi-m11q`
on `macos-26`, using the `UNIXNU_UNIQUE_CHIP_ID` secret. It uploads
`Mu-m11q.img` and `package.manifest.json` on success, or build logs on failure.
See `HANDOFF.md` for the exact bring-up sequence.
