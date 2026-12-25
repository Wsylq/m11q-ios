# m11q bring-up handoff

## State

- Hardware audit complete and read-only: live FDT, `/proc/iomem`, GPT, boot
  images and device properties were captured in the porting workspace.
- Physical microSD backup exists in the workspace; the card itself was never
  modified.
- This repository and `uefi-m11q` contain authored configuration and firmware
  sources, but **no image has been built by CI or booted on the phone**.

## Immediate sequence

1. Run local Python/TOML/static checks and `git diff` review in both repos.
2. Commit and push `Wsylq/m11q-ios` and `Wsylq/uefi-m11q` (no AI attribution).
3. Set GitHub repository secret `UNIXNU_UNIQUE_CHIP_ID` to a nonzero 1-16 hex
   digit device seed; dispatch or let the main push run `package.yml`.
4. Iterate on CI failures: ArmCpu GICv2 compile, DSC includes/timer PCDs,
   submodules, duplicate FILE_GUID, payload cap 57 MiB.
5. Inspect `Mu-m11q.img` geometry before any hardware step:
   - base `0x80000000`, kernel offset `0x8000`, ramdisk offset `0x00800000`,
     tags offset `0x04800000`, pagesize 2048, header_version 1;
   - payload volume `M11QESP`, cap 60 MiB; ramdisk `0x80800000..0x84400000`,
     tags/DTB `0x84800000..0x84a00000`;
   - nothing may overlap the XPU hole `0x84a00000..0x8eefffff`.

## Before any hardware write

- Confirm the exact restore path for `boot` (`mmcblk0p62`, 64 MiB) and a
  matching stock Samsung Odin/TWRP package.
- Never touch the microSD (`mmcblk1*`) and never touch EFS.
- Prefer diagnosing with serial UART at `0x78af000`, IRQ 107, before flashing.
- Samsung ABL has no `fastboot boot`; stock boot image is header v2 with DTB
  at `0x181f00000`, while this port plans header v1 plus appended DTB. Treat
  ABL acceptance as an open risk until proven.

## Open questions

- Final `owned_memory_size`: `0x60000000` proposed, `0x68000000` alternative.
- `HAS_PSCI_MEMPROTECT_FAILING_ERRATA`, `PcdClusterCount` and exact
  `TzAppsRegnAddr/Size` values are unverified for this SDM450.
- SimpleFbDxe stride assumption (width x 4 = 2880) versus live fb0 stride 2944.
- Payload may exceed 57 MiB usable cap; shrink content or revise geometry.
