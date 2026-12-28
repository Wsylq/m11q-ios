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

## Integrated Linux package build (2026-12-28)

A local WSL2 Ubuntu integrated release build using pinned UniXNU b936519, the
Linux toolchain at `/opt/unixnu-linux` and a local nonzero test seed completed
through the verify step with `scripts/package.sh --os ios-16.7.16-20H392
--uefi ../uefi-m11q --target RELEASE --no-deps`. This is a host build, not a
hardware boot; the physical microSD was not touched.

- `Mu-m11q.img` (copied from `boot/boot.img`): 63,406,080 bytes, sha256
  `9a9e42ce817885789f353d41c21f5856539e63ff4c77a1bdd3811eb83cada814`.
- `SILICIUM_UEFI.fd`: 3,145,728 bytes, sha256
  `a129a41762694cb53ec4ccd1568f38b6a4284eb513a51f881118065066daea41`.
- Boot header v1, 2048-byte pages, kernel load address `0x80008000`, ramdisk
  load address `0x80800000` (60 MiB, ending at `0x84400000`), tags
  `0x84800000`, and no second or recovery-DTBO payload. The 488,428-byte
  kernel field is a gzip stream of the 192-byte `BootShim.bin` plus the FD,
  with the 4,727-byte `m11q.dtb` (sha256
  `575e9f7bf3387ade66dace71fa7d9c7b5bb7c9a0f919a7489bc22f2c182212fb`)
  appended after the gzip stream.
- The ramdisk field equals `payload.img` (60 MiB, sha256
  `0060763ec0c33ade5270a5d7811e9bea7154d1cd7f8f2f854b828b258f36e53c`),
  FAT32 label `M11QESP`, containing `EFI/UniXNU/unixnu.toml` with args
  `-v smp=1 serial=3 debug=0x14e`, the entry-probe-patched `kernel.macho`
  (55,648,256 bytes) and `kernel.macho.adt` (14,072 bytes). The ramdisk ends
  at `0x84400000` and the tags/DTB window ends below the XPU/TZ hole at
  `0x84a00000`.
- The kernel before payload entry-probe patching is 55,648,256 bytes, sha256
  `0201346b6a952878acfbc666fb0b0be6e481773c5d4fed57a9e89ec064d9a015`.
  The prelink candidate keeps executable bytes unchanged and remains
  runtime-unqualified.
- The build needs the device XNU patches in this repository
  (`linux-clang-kalloc-pointee-type.patch`, `uio-stackbuf-alignment.patch`,
  `apfs-vfs-getvfs-with-vfsops.patch`), the XnuPrelink sparse-index patch and
  the device-owned `scripts/emit-prelink-m11q.py`. The prelink adapter checks
  the iOS 16.7.16 Libm literal pool at `0xFFFFFFF005B8C054` (`0x4CC` bytes,
  sha256 `73df5b757c53532583e3686b7d93df11ec1f5dd8c201d05502654a7812cc385f`)
  and its surrounding `ret`/prologue pair before running the kit tool.
- All five `[firmware] patches` in `board.toml` applied to the shared
  `mu_basecore` feed. The `uefi-m11q` MuPatch blobs must stay CRLF bytes
  (`*.patch -text`) because the feed stores CRLF sources.
- Local artifacts belong to the local test seed; CI artifacts will differ
  when `UNIXNU_UNIQUE_CHIP_ID` resolves to the repository secret. Host
  verification does not establish ABL acceptance, runtime behavior or a
  hardware boot.
