# m11q bring-up handoff

## State

- Hardware audit complete and read-only: live FDT, `/proc/iomem`, GPT, boot
  images and device properties were captured in the porting workspace.
- Physical microSD backup exists in the workspace; the card itself was never
  modified.
- A local WSL2 integrated Linux release build on 2026-12-28 (pinned UniXNU
  b936519, device commit `f4f2915`, local test seed) passed and produced
  `Mu-m11q.img` (63,406,080 bytes, sha256 `9a9e42ce...`) plus
  `package.manifest.json` and `SILICIUM_UEFI.fd` (sha256 `a129a417...`).
- The local image geometry and payload were parsed and verified; the full
  hashes and contents are in `NOTES.md`. No image has been booted on the phone
  and the GitHub workflow has not yet completed on a fresh hosted runner.

## Immediate sequence

1. Both repositories are pushed (no AI attribution). The `uefi-m11q` commit
   `c87796e` keeps the MuPatch bytes CRLF so plain `git apply` succeeds against
   the CRLF `Mu_Basecore` feed; push later `m11q-ios` changes before expecting
   a fresh package run.
2. Let `package.yml` run on the arm64 `macos-26` runner when capacity is
   available (or dispatch it manually). The repository secret
   `UNIXNU_UNIQUE_CHIP_ID` already exists; CI artifacts will differ from the
   local test-seed artifacts.
3. Compare the fresh CI `package.manifest.json`, `Mu-m11q.img` geometry and
   `SILICIUM_UEFI.fd` against the local verified values. If CI fails, inspect
   compiler, payload-size and DT logs.
4. Inspect `Mu-m11q.img` geometry before any hardware step:
   - base `0x80000000`, kernel load `0x80008000`, ramdisk load `0x80800000`,
     tags `0x84800000`, pagesize 2048, header_version 1;
   - kernel field is gzip(BootShim + FD) followed by the 4,727-byte DTB;
   - payload volume `M11QESP`, 60 MiB; ramdisk ends at `0x84400000`, tags/DTB
     window is `0x84800000..0x84a00000`;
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
- Payload content fits the 57 MiB usable cap (kernel ~53.1 MiB plus ADT and
  config) in the 60 MiB container; verify fresh CI payload packing reports the
  same margin. Host build success does not verify ABL acceptance.
