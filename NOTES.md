# m11q notes

## Provenance

Hardware values in `board.toml`, `soc/msm8953/` and `dts/m11q.dts` come from
read-only captures of the live SM-M115F running stock CherishOS Android 13
(kernel DT model `SAMSUNG SDM450 QRD MP1`, compatible `qcom,sdm450`,
`qcom,msm-id = <0x152 0x0>`, `qcom,pmic-id = <0x16 0x25 0 0>`,
`qcom,pmic-name = "PMI632"`). The captures and boot/recovery/dtbo/vbmeta
images are stored outside this repository in the porting workspace.

No public Samsung SM-M115F vendor kernel repository was verified, so no
vendor DT refer pin is recorded in `feeds.toml` or `unixnu.lock`.

## Live device facts

- `/proc/iomem` System RAM: `10000000-849fffff`, `86800000-86bfffff`,
  `8d000000-8d5fffff`, `8ee00000-9effffff`, `9fb00000-ffffffff`.
  `84a00000-8eefffff` is the TZ/XPU protected region and must never be mapped.
- `ss_plog` occupies `9f900000-9fafffff`; `ramoops` at `9fb00000 + 1 MiB`.
- Live GIC node `interrupt-controller@b000000` has compatible
  `qcom,msm-qgic2`, reg `0xb000000+0x1000`, `0xb002000+0x1000`.
  The shared DTSI adds `arm,gic-400` so ArmCpu's GICv2 matcher accepts it.
- Live timer interrupts are `<1 2 0xff08>, <1 3 0xff08>, <1 4 0xff08>,
  <1 1 0xff08>`; m11q keeps those values consistently.
- Live root `interrupt-parent` pointed at a wake GIC; m11q sets
  `interrupt-parent = <&intc>` so every enabled node resolves through the
  exported `intc` provider.
- Live `cpus` has MPIDR `0x0..0x3` and `0x100..0x103`, all Cortex-A53, and no
  `timebase-frequency`; the m11q DTSI adds 19.2 MHz.
- Live `qseecom@84a00000` is compatible `qcom,qseecom` with reg
  `0x84a00000 + 0x01900000`. `TzAppsRegnAddr`/`TzAppsRegnSize` in the UEFI
  ConfigurationMapLib are therefore unverified and documented as such.

## Why the 60 MiB payload

Stock boot image is header v2, kernel at `0x80008000`, ramdisk at
`0x82000000`, tags at `0x81e00000`, pagesize 2048. The format-2 image uses
`base=0x80000000`, `kernel_offset=0x8000`, `ramdisk_offset=0x00800000`,
`tags_offset=0x04800000`, so the ramdisk starts at `0x80800000` and the
tags/DTB window begins at `0x84800000` (4 MiB after a 60 MiB ramdisk). The XPU
hole starts at `0x84a00000`, so both ramdisk and tags/DTB stay clear of it.
The package tool caps payload size at 95% (57 MiB); if content exceeds that,
revise kernel size, trust cache or geometry rather than crossing the hole.

## Boot image / ABL risk

Samsung ABL is not fastboot. The stock image's header v2 carries DTB fields
at `0x181f00000`; pinned b936519 packaging emits header v1 with an appended
DTB. Acceptance by this ABL is unverified. `dts/m11q.dts` also has a static
`/chosen` initrd range as mitigation for UniXNURamDiskDxe, but a restore path
for `boot` must exist before the first flash attempt.
