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
- The local image geometry and payload were parsed and verified. GitHub
  package run `52234095389` on commit `6a6ee57` also succeeded on the arm64
  `macos-26` runner: `Mu-m11q.img` is 63,518,720 bytes, sha256
  `fc74a015...`, with the same geometry and DTB. CI hashes and payload details
  are in `NOTES.md` and `porting.toml`. No image has been booted on the phone.

## Immediate sequence

1. Both repositories are pushed (no AI attribution). The `uefi-m11q` commit
   `c87796e` keeps the MuPatch bytes CRLF so plain `git apply` succeeds against
   the CRLF `Mu_Basecore` feed; push later `m11q-ios` changes before expecting
   a fresh package run.
2. `package.yml` succeeded for commit `6a6ee57` (run `52234095389`). Each later
   push triggers it again; let it finish on the arm64 `macos-26` runner and
   compare the artifact against run `52234095389` and the local values. The
   repository secret `UNIXNU_UNIQUE_CHIP_ID` supplies the CI seed; CI artifacts
   differ from the local test-seed artifacts.
3. If CI fails, inspect compiler, payload-size and DT logs in the run.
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
- Payload content fits the 57 MiB usable cap (CI kernel 56,565,760 bytes plus
  14,072-byte ADT and config fit the 60 MiB container). Host and CI build
  success does not verify ABL acceptance.
