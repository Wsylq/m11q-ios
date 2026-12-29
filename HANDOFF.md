# m11q bring-up handoff

## State

- Hardware audit complete and read-only: live FDT, `/proc/iomem`, GPT, boot
  images and device properties were captured in the porting workspace. The
  physical microSD was never modified.
- A local WSL2 integrated Linux release build on 2026-12-28 (pinned UniXNU
  b936519, device commit `f4f2915`, local test seed) passed and produced
  `Mu-m11q.img` (63,406,080 bytes, sha256 `9a9e42ce...`) plus
  `package.manifest.json` and `SILICIUM_UEFI.fd` (sha256 `a129a417...`).
- GitHub package run `52234095389` on commit `6a6ee57` succeeded on the arm64
  `macos-26` runner: `Mu-m11q.img` is 63,518,720 bytes, sha256
  `fc74a015...`. CI hashes and payload details are in `NOTES.md` and
  `porting.toml`.
- Hardware bring-up on the SM-M115F (2026-12-28..29): DEBUG boot images were
  flashed only to the internal `boot` partition (`mmcblk0p62`) through TWRP,
  after the verified backup (`backups/boot-backup-43a55a34.img` in the local
  workspace). Readback sha256 was verified after each flash; the physical
  microSD (`mmcblk1*`) was never touched.
- Observed on the phone: Samsung ABL accepts the header v1 image and boots
  UniXNU; the payload loads XNU, which runs through MMU setup, platform
  expert, `PE_init_iokit`/`InitIOKit` plus startup kext loading
  (`readStartupExtensions`, `OSKext::load`), and `mac_policy_initmach`. No
  kernel text ever appears because `osfmk/console/video_console.c` supports
  only 8/16/30/32 bpp while the m11q framebuffer is 24 bpp (the earlier
  "24bpp console" device changes do not cover that switch). Progress is
  observed through painted framebuffer band markers from a local debug patch
  to UniXNU `scripts/patch-xnu-entry-probe.py` (not part of this repository).
- The marker probe originally placed its alias window at
  `align2MB(_static_memory_end)+64MB`, inside early `kernel_map` VA space;
  kext-loading allocations replaced those mappings, so some paints were lost
  and produced an apparent stall between `mac_policy_initmach` and
  `vnguard_policy_init`. The probe now uses a fixed high kernel VA
  (`0xfffffffb00000000`) that early allocations cannot reach.
- `debug-boot-bisect-markers.img` (sha256
  `640143653225cecca6eaa76fa11185c0c2b805bb566aff386aacbf4ed4bdcf79`,
  flashed 2026-12-29, readback matched) showed on the phone: yellow bands
  5-8 (setup, `PE_init_iokit`, `initialize_screen`,
  `vm_commpage_text_init` returned), dark band 9
  (`mac_policy_initmach` did not return), yellow bands 10-13
  (`loadSecurityExtensions` prologue, `copyKexts`, `withCollection`, first
  `safeMetaCast`), dark bands 14-15. The stall is inside the
  `OSKext::loadKextWithIdentifier(const char*,...)` call at `0x79b9084`
  (security-extension kext load), not before it. iOS UI has not appeared
  yet.
- Next DEBUG image (to be built): fixed-alias markers inside the
  `loadKextWithIdentifier` chain (`reach` at `0x79b9084`, loop checks
  `safeMetaCast#3/#2`, `OSKextLog#2`, `loadKernelComponentKexts` call,
  `recordIdentifierRequest`, `safeMetaCast#1`, failure log, both unlock
  sites).

## Immediate sequence

1. Both repositories are pushed (no AI attribution). The `uefi-m11q` commit
   `c87796e` keeps the MuPatch bytes CRLF so plain `git apply` succeeds against
   the CRLF `Mu_Basecore` feed.
2. Bisect the `loadKextWithIdentifier(const char*,...)` call at `0x79b9084`
   inside `loadSecurityExtensions` (band 5 setup, band 6 reach the call
   before callee, bands 7-15 inside the loop and the 7-arg
   `loadKextWithIdentifier`). Every marker repaints unless its call never
   returns; the first dark band identifies the failing step. Note: kpi
   pseudoextension loads during `readStartupExtensions` may have already
   painted interior markers (pollution), so the `loadKernelComponentKexts`
   call marker is included to detect that.
3. Continue marker-guided bring-up through the rest of
   `_kernel_bootstrap_thread` (after `serial_keyboard_init`: `vm_page_init_local_q`,
   `thread_bind`, `vm_free_delayed_pages`, `vm_pageout`), then toward
   `launchd`/userspace.
4. Make the kernel console render on the 24 bpp framebuffer (add 24 bpp
   support or switch the boot video mode to 32 bpp) so kprintf/panic text and
   later XNU logs are visible without band probes.
5. Inspect `Mu-m11q.img` geometry before any hardware step:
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
- Samsung ABL has no `fastboot boot`; flashing goes through TWRP
  `dd` to the internal `boot` partition only, with a verified backup and a
  readback hash check.

## Open questions

- Final `owned_memory_size`: `0x60000000` proposed, `0x68000000` alternative.
- `HAS_PSCI_MEMPROTECT_FAILING_ERRATA`, `PcdClusterCount` and exact
  `TzAppsRegnAddr/Size` values are unverified for this SDM450.
- SimpleFbDxe stride assumption (width x 4 = 2880) versus live fb0 stride 2944.
- Which `OSKext::loadKextWithIdentifier` step stalls inside the
  security-extension load (next marker image pending).
- How to make video console output visible at 24 bpp.
