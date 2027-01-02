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

## GitHub Actions package verification (run 52234095389)

The `package` workflow on the arm64 `macos-26` runner succeeded for commit
`6a6ee57` in 12m36s (run
[52234095389](https://github.com/Wsylq/m11q-ios/actions/runs/52234095389)).
The `Mu-m11q` artifact contains `Mu-m11q.img` and `package.manifest.json`:

- `Mu-m11q.img`: 63,518,720 bytes, sha256
  `fc74a01571e05574ce9eab843a3c51e95776e3af942c71532013446a56dd86c0`.
- `package.manifest.json`: 7,750 bytes, sha256
  `4661f39563ab5f7f6421de2d451df67e5e45fb71a602c0a15fa4ecb6b13831d3`.
- Manifest outputs: `boot.img` matches the image above; `payload.img` is
  62,914,560 bytes, sha256
  `f949a2e3085c09c697534693ecb3a179b3e6d484fb0da0f94f7b2f07015f1457`;
  the pre-entry-probe `kernel.macho` is 56,565,760 bytes, sha256
  `a94da9690c9a455f58ad5cd54de5fc0dfdeec705a72222c7d9e9d9974caf99f5`.

Parsing the CI image confirmed the same layout as the local build:

- Android header v1, 2048-byte pages, `kernel_size` 600,903 at
  `kernel_addr 0x80008000`, `ramdisk_size` 62,914,560 at
  `0x80800000..0x84400000`, `tags_addr 0x84800000`, and no second or
  recovery-DTBO payload. The kernel, ramdisk and tags/DTB window do not
  overlap the XPU/TZ hole `0x84a00000..0x8eefffff`.
- The kernel field is a gzip stream that expands to 3,145,920 bytes: the
  192-byte `BootShim.bin` plus a 3,145,728-byte `SILICIUM_UEFI.fd` (sha256
  `401ff295be6cece02c077314ea6ef1a80baa4caeb0f43a911e7468c774f3b490`,
  `_FVH` at offset 40). The 4,727-byte DTB tail (sha256
  `575e9f7bf3387ade66dace71fa7d9c7b5bb7c9a0f919a7489bc22f2c182212fb`)
  is identical to the locally generated `hardware.dtb`.
- The ramdisk equals manifest `payload.img`; its FAT32 volume `M11QESP`
  contains `EFI/UniXNU/unixnu.toml` (348 bytes, args
  `-v smp=1 serial=3 debug=0x14e`), `EFI/UniXNU/Payloads/kernel.macho.adt`
  (14,072 bytes) and the entry-probe-patched `kernel.macho` (56,565,760 bytes,
  sha256 `e0170075b85e4943c658d58ee5f095c9c1b14ec9cd6ab7bc32fcdc3d9c75a5ba`).

The CI and local artifacts differ in hashes and kernel size because the build
environment and `UNIXNU_UNIQUE_CHIP_ID` seed differ; neither has been booted
on hardware.

## Hardware bring-up observations (2026-12-28..29)

All tests flashed only the internal `boot` partition (`mmcblk0p62`) from
TWRP after taking the verified backup; TWRP readback sha256 matched the pushed
file for every image. The physical microSD was never written. Progress is read
from painted framebuffer bands (720x1560, 24 bpp): the kernel video console
(`osfmk/console/video_console.c`, `vc_paint_char`) handles 8/16/30/32 bpp only,
so no kernel text can appear at 24 bpp. Bands are painted by a local debug
patch to UniXNU `scripts/patch-xnu-entry-probe.py` (not in this repository);
band N (starting at band 5) is an alias-window region of the framebuffer.

- Stage probes confirmed UEFI handoff, early XNU entry, MMU init, platform
  expert and console setup, then `PE_init_iokit` -> `InitIOKit` ->
  `readStartupExtensions()` (which loads the startup/prelinked kexts on the
  kernel bootstrap thread before `mac_policy_initmach`) -> `OSKext::load` and
  `mac_policy_initmach` returning.
- Intermittent-looking stalls between `mac_policy_initmach` and
  `vnguard_policy_init` were traced to the marker probe's alias window:
  `align2MB(_static_memory_end)+64MB` lies in early `kernel_map` VA space,
  which the kext-loading allocations overwrite. Paints after those
  allocations (e.g. the post-`loadKextWithIdentifier` return band) were lost
  even though the call returned. The probe now uses a fixed high kernel VA
  (`0xfffffffb00000000`; L1 index 0xEC under the BCM2837 subpage-L1 38-bit VA
  layout, within `init_ptpages` coverage and far above kernel_map).
- `debug-boot-ladder-markers.img` (sha256
  `4930cc3b2a870f71687ba05aa097e588b66464b8e3de0cbf04e5915c80165509`)
  showed only band 5 yellow: the `loadKextWithIdentifier(const char*,...)`
  call at `0x79b9084` inside `loadSecurityExtensions` did not return.
- `debug-boot-bisect-markers.img` (sha256
  `640143653225cecca6eaa76fa11185c0c2b805bb566aff386aacbf4ed4bdcf79`,
  flashed 2026-12-29, readback matched) showed yellow bands 5-8 (setup,
  `PE_init_iokit`, `initialize_screen`, `vm_commpage_text_init` returned),
  dark band 9 (`mac_policy_initmach` did not return), yellow bands 10-13
  (`loadSecurityExtensions` prologue, `copyKexts`, `withCollection`, first
  `safeMetaCast`), dark bands 14-15. The stall is inside the
  `OSKext::loadKextWithIdentifier(const char*,...)` call at `0x79b9084`
  during the security-extension loads (AppleMobileFileIntegrity, CoreTrust,
  AppleImage4, Sandbox have `AppleSecurityExtension=true` in the
  kernelcache prelink info).
- `debug-boot-loop2-markers.img` (sha256
  `4ac307516c1b06de39105c8763e3db908d6f75348e17aae28ab0611265f546bb`)
  showed bands 5-9 yellow, band 10 dark, bands 11-12 yellow, band 13 dark,
  band 14 yellow, band 15 dark: the security-extension LOID call returned
  and the loop advanced. The interior 7-arg LOID markers (bands 11-15) were
  polluted by earlier `readStartupExtensions` loads of `Libm` and
  `corecrypto`.
- `debug-boot-loop3-markers.img` (sha256
  `6d6106f34bc38d3ce35e8bbe6189e713fec8cf2f0e6b862124b62356202fc71b`)
  added `reach` markers on the synchronous-exception and IRQ entry paths.
  Photo shows bands 5-6 yellow, bands 7-15 dark: execution reached
  `_InitIOKit` setup and then took a synchronous exception
  (`_fleh_synchronous`/`_sleh_synchronous`), with no IRQ entry and nothing
  after the LOID return. The run-dependent stop is an intermittent
  synchronous fault.
- The 24 bpp text console is enabled for the next DEBUG image:
  `patches/xnu/video-console-24bpp.patch` is in the OS profile series and
  adds `vc_paint_char_24` plus 24 bpp clear/scroll/reverse/cursor paths;
  DarwinBoot `BootVideo.h` sets `Video[1]=0` so `PE_create_console` selects
  `kPETextMode`; `serial=3` is removed from `kernel_args`. The console is
  acquired in `vcattach()` inside `PE_init_iokit` before
  `mac_policy_initmach` and replays the early msgbuf.
- The 24 bpp console was confirmed on hardware
  (`debug-boot-console.img`, sha256
  `532195fc8b64fd4ffe942d19a2abd91dde4befb6974c9c0bcfafe2da60a56359`,
  flashed 2026-12-30): the phone shows an XNU paniclog rendered as text,
  ending in `Please go to https://panic.apple.com to report this panic`
  after `Panicked task`, `Panicked thread` and register/backtrace lines. The
  top of the dump (`panic(...)` header and the faulting registers) scrolled
  off the 97-row screen.
- `patches/xnu/panic-string-repeat.patch` is added after
  `video-console-24bpp.patch` in the OS series. It repeats the panic string
  (`panic(cpu ... caller ...)` plus `debugger_panic_str`) after the paniclog
  footer, so the abort reason and the register dump produced by
  `panic_with_thread_kernel_state` remain visible at the bottom of the
  screen. `debug-boot-panic-repeat.img` (sha256
  `2b8e254f713e142b37fffaa6a42455332816d91abeb7b2778cc8cfc58601df7a`,
  payload sha `12aed2f3c7f69316c94474339c33575a9530ba56f046ab2e2dda63b3f4b68942`)
  was flashed on 2026-12-30 (readback matched) and shows
  `panic(cpu 0 caller 0xfffffff0046e9f60): "failed to get mix-n-match
  policy: 2"` on the phone.
- AppleImage4 pmap runtime init (`0x46e98cc` in the prelinked kext) calls
  `SecureDTIsLockedDown()` and chooses the DT or DT-less policy ops. BCM2837
  has no KTRR/CTRR, so `SecureDTIsLockedDown()` returned false and the
  DT-less getter returned 2; the generated ADT also had no
  `/chosen/mix-n-match-prevention-status`, `/chosen/boot-manifest-hash` or
  `/chosen/manifest-properties/BNCH`. `patches/xnu/dt-lockdown-after-vm-init.patch`
  adds a flag returned by `SecureDTIsLockedDown()` and set after
  `arm_vm_physmap_init(args)` in `arm_vm_init.c` (keeping early sliding
  decisions false). The local UniXNU copy of `scripts/unixnu/devicetree.py`
  now merges configured child nodes under `[adt.chosen]`, and the profile
  sets the `/chosen` security policy properties, `board-id = 6`,
  `boot-manifest-hash` (48 zero bytes) and `manifest-properties` `BNCH`
  (48 zero bytes). `debug-boot-dtlockdown.img` (sha256
  `f86c0cf245082bafe076ba80f5537fa6a43492f3fb7ee177cf8d808609f4b7a4`,
  payload sha `dcf8e113e904fe5751675d5814732c45d64a8b50beac3c0fa4a22eed960ae8b7`,
  kernel sha `cab7adc9cc7ed49942679519dee345242b472f1803264597b811a19dc94c610a`,
  ADT sha `76324fb5628b0bf852e32ef875d47f6027a928f0a5ca9aa2888c285b07cd59e7`)
  is built and awaits a TWRP flash; the ADT was parsed from payload.img and
  contains the new properties and BNCH.
- Flashing `debug-boot-dtlockdown.img` cleared the mix-n-match policy panic:
  the phone now shows `panic(cpu 0 caller 0xfffffff0073fae90): Undefined
  kernel instruction: pc=0xfffffff... instr=0 @sleh.c:950`. The backtrace
  top shows `lr: 0xfffffff0073fae90` (`handle_uncategorized+0x1f0`),
  `lr: 0xfffffff0073f9e44` (`sleh_synchronous+0x264`), `lr:
  0xfffffff0073f95a4` (`fleh_synchronous+0x28`), i.e. a synchronous
  exception reaches `handle_uncategorized` with `instr = 0`. Because
  `handle_uncategorized` reads the instruction with a `COPYIN` whose return
  is ignored, `instr = 0` is ambiguous between an actual `udf #0`
  (`0x00000000`) at a known `udf` site and a failing `COPYIN` from an
  unmapped `pc`. The photographed console text is doubled and the pc digits
  are overexposed, so the pc cannot be read from the photo.
- `patches/xnu/undef-instr-diag.patch` replaces the `handle_uncategorized`
  panic format with short lines that fit the screenshot and avoid symbol
  resolution: `UndefI` / `pc=%08x_%08x` / `lr=...` / `sp=...` / `fp=...` /
  `instr=... x0=... x1=...` / `spsr=...`, printed from the saved state.
  `debug-boot-undefdiag.img` (sha256
  `2f4571df211c09e3ac1078b1dc9f380281efca726cdf9516984c3f30f102f635`,
  payload sha `c11baeeff7decdd4d3e7e3950dbdbb098531100ea270bbc641c58809178c07f5`,
  kernel sha `0b27fdcfc7e1ffa16616be13b79ae75d263642cf2090e90dbce84e1f84da3d3e`)
  was flashed from TWRP (readback matched) and the console shows
  `pc=fffffff0_04a80038`, `lr=fffffff0_0799dda0`, `x1=fffffff0_07aa25a8`,
  `instr=0`. `lr` is inside the prelinked kernel's `NativeAES`
  (`0x799dd9c` is the `bl` to the IOAESAccelerator C2 constructor), and the
  stale recorded `scripts/data/native-aes-original-bindings.S` absolute
  addresses belonged to a different kernelcache (`f18b4df8...`). In the m11q
  pinned kernelcache (`2ec297ba...`), `com.apple.iokit.IOCryptoAcceleratorFamily`
  is emitted at original `0xfffffff0056d9000` (candidate slid
  `0xfffffff0046d9000`); the recorded C2 target `0xfffffff004a80038` was a
  zero hole in `__PLK_TEXT_EXEC`. The 22 `.set` addresses were re-derived from
  the pinned kext Mach-O and its 181-slot IOAESAccelerator vtable
  (`0xfffffff006ca89f8` original / `0xfffffff005ca89f8` slid) and updated in
  the local UniXNU copy plus the build tree:
  C2 `0xfffffff0046d9038`, D2 `0xfffffff0046d9078`, D1 `0xfffffff0046d907c`,
  getMetaClass `0xfffffff0046d90c4`, start `0xfffffff0046d93ec`,
  getAlgorithmName `0xfffffff0046d93e0`, callPlatformFunction
  `0xfffffff0046d9920`, getWorkLoop `0xfffffff0046d99f4`, performAES(void*)
  `0xfffffff0046d9a24`, performAES(IOMemoryDescriptor*) `0xfffffff0046d9c8c`,
  completeAESQuantum `0xfffffff0046da05c`, performAESQuantum
  `0xfffffff0046da0dc`, performImmediateAES `0xfffffff0046da100`,
  disableHardwareKey `0xfffffff0046da10c`, isKeySupported
  `0xfffffff0046da110`, getSupportedOptions `0xfffffff0046da118`,
  _queueLocked `0xfffffff0046da12c`, _startCommand `0xfffffff0046da244`,
  _completeAES `0xfffffff0046da2ac`, createSpecialKeys
  `0xfffffff0046da420`, gMetaClass `0xfffffff006a11050`. The rebuilt
  `debug-boot-aesfix.img` (sha256
  `de016f11b354603e32347a53720dc7a5b6bc45403b78b007caae22c4a8439628`,
  payload sha `6780c2f1db176ee802802d7831b42964b54f3aa0b8b9a9be8f28e86c266bb4b7`,
  kernel sha `f6d6cdd33af6dc2c50fd1afb24ddc923d316b11fdf3ce59988349e9fb8bd3797`)
  has all six native branches targeting valid IOCrypto starts and no stale
  `0x4a80xxx` targets. Flashing it from TWRP (internal `mmcblk0p62`, readback
  matched) cleared the undefined-instruction panic; the next on-phone panic is
  `panic(cpu 1 caller 0xfffffff0046ef62c): "performAES: 0xe00002c7"`. The
  caller is `com.apple.security.AppleImage4`'s `performAES` wrapper
  (`0x46ef3e0`), called from its nonce-manager init loop (`0x46ed9ec` over 11
  domain entries in the table at candidate `0xfffffff005caef20`); every entry
  stores key selector `0x8a4` at `+56`. The wrapper passes
  `IOAESKeyData{bits=128, bytes=0, selector=0x8a4}`, zero IV,
  `IOAESEncrypt`, 16 bytes, offsets/callback zero through vtable slot `+0x550`
  of the service returned by `waitForMatchingService("IOAESAccelerator")`.
  That service is UniXNU's `NativeAES` subclass (registered by
  `native-aes-personality.patch`, matched because `kIOProviderClassKey`
  matches subclasses); its `performAES` returned `kIOReturnUnsupported`
  (`0xe00002c7`) for any nonzero selector. iOS UI has not appeared; no boot
  claim is made beyond the observed band photos and console photo.
- `drivers/SoftwareAES/NativeAES.cpp` (pinned UniXNU submodule; the build tree
  symlinks it) now accepts selector `0x8a4` in `isKeySupported` and in
  `NativeAES::performAES(IOMemoryDescriptor*,...)`: it substitutes a fixed
  128-bit software key (ASCII `m11q-img4-aeskey`) for that hardware key slot,
  keeping selector 0 raw-key behavior and returning `kIOReturnUnsupported`
  for every other nonzero selector (including the KAT's `2001`). A KAT check
  for selector `0x8a4` verifies AES-128-CBC of 16 zero bytes with zero IV =
  `414be3fb5a4da84b4c999a249f5bc403`. The rebuilt DEBUG image
  `debug-boot-aeskey.img` (sha256
  `e1cbd04ee4eb0d4ada219ed57f6b3262152d5372532ada30989f55bb90dc5883`,
  64,055,296 bytes; payload sha
  `99a2c350fe1b02f1f41b80efd8b5cbb291e8be1dbb6a79290eb13d705e7a5fe7`,
  kernel sha `25e2cc8780b81a4765ba04534968d5643e4fe58bbcafc01ab80feb347f99986f`)
  has `NativeAES::isKeySupported` true for `0` and `0x8a4`, the new
  `performAES` at `0xfffffff00799e5e0` (vtable slot `0xfffffff0071fa6e8`),
  and awaits a TWRP flash. The local source change lives in the UniXNU
  checkout; no `aes-interface-audit.json` is present so the recorded `.S`
  bindings are still used.
- Flashing `debug-boot-aeskey.img` via TWRP (internal `mmcblk0p62`,
  readback matched) cleared the `performAES: 0xe00002c7` panic. The phone
  photo (`6398beff...jpeg`) shows a double-printed console panic:
  `panic(cpu 2 caller 0xfffffff0047176a0): "AMFI: No PMGR?\n"
  @ConfigurationSettings.cpp:152`. That string lives in
  `com.apple.driver.AppleMobileFileIntegrity` at candidate VA
  `0xfffffff003e262b5` (caller block `0xfffffff004717664`, panic wrapper
  LR `0xfffffff0047176a0`). The AMFI developer-mode setup at
  `0xfffffff0046fe730` loads the "booted in a VM" byte
  `[0xfffffff005cb67ad]` (zero in the pinned kernelcache) and at
  `0xfffffff0046fe74c` does `cbnz w8, 0xfffffff0046fe7d8`; since the byte
  is zero it calls `waitForMatchingService("ApplePMGRNub")` and panics
  when the service is absent (no ApplePMGR on m11q). The VM path at
  `0x46fe7d8` skips both the lookup and the property read.
- `scripts/emit-prelink-m11q.py` now post-processes the prelinked candidate:
  after the kit prelink emits it, `patch_amfi_pmgr()` checks the word at
  `0xfffffff0046fe74c` is `0x35000468` (`cbnz w8, 0xfffffff0046fe7d8`) and
  writes `0x14000023` (`b 0xfffffff0046fe7d8`), then updates
  `candidate_sha256` and records `m11q_post_prelink_patches` in the
  report. The rebuilt DEBUG image `debug-boot-amfipmgr.img` (sha256
  `a1f533847317f6933ac1e9c919323f8cad4bfa732b22440a7c02d33f5f6e74b4`,
  64,055,296 bytes; payload sha
  `80631a4ccf78a76e9cb2a94f91e2d5c6f216706df4c0dac8e8e8b912531b769b`,
  kernel sha `7098f61512bef2203e5ed15a8d9dc7b1b78e5870d2dbf446f59004e9d3f61b19`)
  was host-verified (patched word `0x14000023` at `__PLK_TEXT_EXEC`
  offset `0x19ee74c`, report sha matches); flashed via TWRP to internal
  `mmcblk0p62` (`bs=2048 count=31277`, readback matched) 2027-01-01, awaits
  phone photo.
- Flashing `debug-boot-amfipmgr.img` via TWRP (internal `mmcblk0p62`,
  readback matched) cleared the `AMFI: No PMGR?` panic. The phone photo
  (`f3ed85dc...jpeg`, double-printed console) shows a stackshot footer and
  `panic(cpu 0 caller 0xfffffff007953df0): "Failed to mount root device"
  @IOKitBSDInit.cpp:971`. The caller matches the return site after the
  `bl _panic` at `0xfffffff007953dec` inside `_IOFindBSDRoot`
  (`0xfffffff0079531a0..0xfffffff007953ea4`), which waits for an `IOMedia`
  root device and panics after `ROOTDEVICETIMEOUT`/10 mount attempts because
  no storage or root-volume driver is present yet. AMFI passed and the
  kernel now reaches `bsd_init` root-device lookup; the next milestone is a
  read-only eMMC/SDHCI block device for SDCC1 (`sdhci@7824900`) that exposes
  the userdata SHNGROOT windows (OS/SystemOS) so APFS can mount a root volume.

## Read-only eMMC storage milestone (2027-01-01, host-verified)

- Added a board-local storage archive `build/ram-block/libRamBlock.a`,
  selected by `CONFIG_XNU_NATIVE_RAM_BLOCK=y` in `configs/m11q_defconfig`.
  `board.toml` now lists the complete archive plan explicitly (the arch
  defaults plus `build-m11q-storage.py`), so all build-stage components stay
  selected.
- `package/m11q_emmc.c` is a read-only SDCC1 eMMC driver for
  `sdhci@7824900`: GCC_SDCC1 gating, 400 kHz init and 50 MHz clock, 18 V /
  8-bit / high-speed switch, ADMA2 with PIO fallback, GPT lookup for
  `userdata`, SHNGROOT header/window lookup and a chunked raw sector read
  API. It has no write API. Boot arguments are `mmcroot` (default
  `userdata`) and `mmcdma` (default 1); log prefix is `M11Q MMC:`.
- `package/NativeRamBlock.cpp` (plus the pinned upstream `SparseDisk.h`,
  `PersistOverlay.h`, `DirectDisk.h`, `SeedDisk.h`) now exposes the SHNGROOT
  `OS` and `SystemOS` windows as read-only `IOMedia` volumes with
  `kIOPropertyMediumTypeSolidStateKey`; writes return `kIOReturnNotWritable`.
  With `packed_data_ramdisk = false` and no Data seed, the eMMC branch runs.
- The pinned upstream `NativeRamBlock.cpp` declares six optional
  `native_ufs_store_*` hooks as `weak_import`; the kernel link cannot leave
  weak imports undefined. `package/m11q_ramblock_weak.c` supplies weak hidden
  defaults (mode 0, GPT check 0, open/read/write/sync failure), keeping the
  persistence overlay compiled but inactive at runtime.
- `package/storage-bindings.json` pins the m11q pinned kernelcache
  (`2ec297ba...`, prelinked `7098f615...`, slide `-0x1000000`) and the
  190-slot `IOBlockStorageDevice` vtable from candidate `0xfffffff005c73f50`
  (176 kernel-bound slots, 14 pure-virtual slots). `scripts/build-m11q-storage.py`
  compiles the C++/C objects, binds 11 `IOStorageFamily` imports and archives
  them; the archive log reports `176 kernel-bound slots` and bindings sha256
  `b578cfd6e41fddccd5ceae32fdb50e72476f50b0031657c0360bc10bdc6042f3`.
- `board.toml` `[payload.adt]` now sets `root_match_volume_uuid =
  "DADD93F8-DBBF-4B17-A1DF-0F11E64172F7"` (iPhone10,3 16.7.16 20H392 `OS`
  APFS volume) and `packed_data_ramdisk = false`. The generated payload
  contains `/chosen/root-matching` with `IOProviderClass = IOMedia` and that
  UUID, and `/chosen/memory-map` with no RAMDisk/PackedRAMDisk entries.
- Integrated DEBUG build succeeded on 2027-01-01 at device commit
  `f6a82bd6789f7ed1e24aa171f526d64b43e92103`:
  `debug-boot-emmc.img` is 64,055,296 bytes, sha256
  `2c9f6c6b95223c6e9dd12884dbcabe94fc38659010e242a8647e501c6b03a078`;
  payload sha256
  `bfbff0f78abd35b25328566bdda0e96aac56f2e209cece411f6aa6f2ef8767e5`;
  kernel sha256
  `f3b50802ea219d4b8f9f44244636fe327b5a87d53378d12106b4f7eff7e5a84c`;
  payload-kernel sha256
  `754b3365ec66987ff588ba228170f264b9fbc316f8a94599f2a52939546c10b8`;
  ADT sha256
  `7d1390532de4a48363dfc972ed6f021444b4c286019b7afeef8dcc81f2e46e63`;
  `data_ramdisk_sha256` and `trust_cache_sha256` are null. The kernel image
  contains `_m11q_mmc_open_window`, `_m11q_mmc_read_raw`, the guarded
  `NativeRamBlock` personality and the `M11Q MMC:` strings.
- The clean image was flashed via TWRP to internal `mmcblk0p62` on 2027-01-01
  (readback matched) and the phone photo shows the same root mount panic
  `@IOKitBSDInit.cpp:971`; in the rebuilt kernel `_IOFindBSDRoot` shifted by
  `0x8000` and the panic return address is `0xfffffff00795bdf0` after
  `bl _panic` at `0xfffffff00795bdec`. The earlier `M11Q MMC:` lines had
  scrolled off the console.
- A temporary diagnostic build `debug-boot-emmc-diag.img` (sha256
  `b117b2644d8e9f12d86504851658c6786b78ee4600e1ff7c0c50660ead8e0c82`;
  payload sha `cf153a9d...`, kernel sha `6c06ab1d...`) panicked on the
  missing SHNGROOT header so the status stayed on screen after the
  panic-string repeat. It was flashed via TWRP to internal `mmcblk0p62`
  (readback matched) and the phone photo shows
  `M11Q MMC DIAG part=0xb41800 nsect=110340056 fs=F2FS dma=1 magic=00000000
  @m11q_emmc.c:666` at caller `0xfffffff0079ab9f0` inside
  `_m11q_mmc_open_window`. This confirms on hardware: SDCC1 card init and
  50 MHz 8-bit high-speed mode, ADMA2 reads, GPT `userdata` at sector
  `0xb41800` with 110,340,056 sectors (about 52.6 GiB), F2FS signature on the
  stock Android partition, and no SHNGROOT header (`magic=00000000`). The
  temporary diagnostic panic was removed and the committed clean source was
  restored.
- A host build on 2027-01-01 from the local
  `F:/Porting-IOS/ipsw/iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw`
  (profile windows `OS` and optional `SystemOS`) produced
  `userdata-root.img` (8,380,219,392 bytes, sha256
  `2c2aca3feb7585c91b80ec6b50cc1888ac9315f4c77d981566de5dd902eabefa`,
  copied to `F:/Porting-IOS/work/m11q-userdata/`). The SHNGROOT manifest
  (sha256 `6d7ac29abd2a32e8a378728c27e6ddf9884efe5f2e5c876f45b4d17a248f40b9`)
  is version 1 with two 512-byte-block read-only windows: `OS`
  5,635,081,728 bytes at `0x100000` (sha256 `6e87bfca...`, GPT with APFS
  container `NXSB`) and `SystemOS` 2,743,074,816 bytes at `0x150000000`
  (sha256 `9cd738f3...`). The image fits the 56,494,108,672-byte userdata
  partition; manifest magic, row fields, header hash and full image hash were
  verified on the host.
- On 2027-01-02 the phone was in TWRP (root, `R9ZN501D6BF`, recovery). `/data`
  and `/sdcard` were unmounted and the full 56,494,108,672-byte internal
  `userdata` partition was backed up over adb `exec-out` through `gzip -1` to
  `F:/Porting-IOS/work/m11q-userdata/userdata-stock-backup.img.gz`
  (5,262,438,528 bytes, sha256
  `eade532303e6ef5f0c4f95d60f795e1fb966b97dcef784208bed70df0a835a1f`).
  `gzip -t` passed and decompression gave exactly 56,494,108,672 bytes with
  raw sha256
  `9493357be910241ffcfc79a178dc6d55c5ceaa214c9f5e8d8b90b040ff83368d`.
  The physical microSD and EFS were not written.
- The SHNGROOT `userdata-root.img` was streamed over adb `exec-in` to internal
  `/dev/block/mmcblk0p78` (`dd bs=4096 count=2045952`, `sync`); full readback
  sha256 matched `2c2aca3feb7585c91b80ec6b50cc1888ac9315f4c77d981566de5dd902eabefa`.
  The clean `debug-boot-emmc.img` (`2c9f6c6b...`) was streamed over adb
  `exec-in` to internal `/dev/block/mmcblk0p62` (`dd bs=2048 count=31277`,
  `sync`); readback sha256 matched. No reboot was issued; the phone remains
  in TWRP for the user to reboot and photograph the console.
- Rebuilding clean `m11q_emmc.c` after removing the diagnostic panic gave a
  new image (`e45cf5ed...`); the payload/ADT differ from the device-verified
  clean image only in nondeterministic build metadata (kernel LC_UUID,
  version timestamp, KCID and the 256-byte ADT `random-seed`), so the
  device-verified clean image remains
  `2c9f6c6b95223c6e9dd12884dbcabe94fc38659010e242a8647e501c6b03a078`.
- Mounting an actual root volume requires the SHNGROOT userdata image flashed
  only after explicit approval and a verified internal `userdata`
  (`mmcblk0p78`) backup; never the microSD or EFS.

## Root mount and root authentication (2027-01-02)

- The user rebooted the phone with the SHNGROOT `userdata-root.img`
  (`2c2aca3f...`) and clean `debug-boot-emmc.img` (`2c9f6c6b...`) flashed and
  photographed the console. The doubled-glyph photo decodes to
  `panic(cpu 0 caller 0xfffffff0076c34fc): rootvp not authenticated after
  mounting @bsd_init.c:1068`. The caller `0xfffffff0076c34fc` is the return
  address after `bl _panic` at `0xfffffff0076c34f8` in `_bsd_init`
  (`0xfffffff0076c2a60..0xfffffff0076c34fc`), and the panic string is at
  `0xfffffff0070c609e`. This is device evidence that `NativeRamBlock`
  published the OS window: `vfs_mountroot()`/`VFS_ROOT()` succeeded and
  `FSIOC_KERNEL_ROOTAUTH` then returned nonzero because the restore OS volume
  is not Apple-sealed or personalized. No serial log was captured; the photo
  is the only phone evidence.
- `patches/xnu/root-auth-bringup.patch` replaces that panic in
  `bsd/kern/bsd_init.c` with
  `printf("M11Q ROOT: unauthenticated root autherr=%d; continuing\n", autherr)`
  for DEBUG bring-up only, and is appended to the profile XNU series. The
  local WSL2 DEBUG build produced `debug-boot-rootauth.img` (64,055,296 bytes,
  sha256 `f77d4364cea2bd16c003b4cdc833bf625de871012a1e725f3eb260887bd97200`;
  payload sha256
  `bb8db704810c45e8e128476a2ab72d77ce701b7914c57abe278aafd2cca3444c`;
  kernel sha256
  `2991dd76e1a89ba72c66b5e830bf7060f58b64c60b4a13b99a573201e791e5d5`;
  payload-kernel sha256
  `063e8fcd17115f067a487128f8beb9416b5c2e13fcbe27c72d999b55b4b92bde`;
  ADT sha256
  `7a00a54f17b877b8e25cab6bfc311f4114b7dbe587ed74a5146c410232c8a4e4`).
  The kernel contains the `M11Q ROOT: unauthenticated root autherr=%d;
  continuing` string; `payload.json` keeps `kernel_args = "-v smp=1
  debug=0x14e"` and null ramdisk/trust-cache/GPU add-on hashes. Host
  `scripts/check-m11q.sh /root/m11q-ci/UniXNU` passed (5 components, 67
  patches, 13 structured areas).
- The image was then flashed via TWRP (`adb exec-in` to internal
  `/dev/block/mmcblk0p62`, `dd bs=2048 count=31277`, `sync`) and the full
  readback sha256 matched `f77d4364...`; no reboot was issued.
- Next: the user reboots and photographs whether launchd starts or the next
  panic appears (possibly DEBUG preemption/locking or dyld/SystemOS issues).
  A later proper fix is owner-signed VerifiedRoot policy objects, not the
  debug bypass.

## Launchd exec and trust cache (2027-01-02)

- The user rebooted with the flashed `debug-boot-rootauth.img` and
  photographed the console. The photo decodes to
  `panic(cpu 3 caller ...): unexpected SIGKILL of launchd with reason --
  namespace 9 code 0x8 description none`, followed by `*** Stackshot
  incomplete *** Bytes filled 2240 =` and the panic.apple.com footer. The
  caller is inside `_psignal_internal`; `bsd/sys/reason.h` defines namespace
  `9` as `OS_REASON_EXEC` and code `0x8` as
  `EXEC_EXIT_REASON_SECURITY_POLICY`, and `bsd/kern/kern_exec.c`
  `process_signature()` creates exactly this reason with no description when
  `imgp->ip_mac_return != 0`. AMFI therefore refused the launchd exec.
  `bsd/kern/kern_sig.c` deliberately panics when initproc (`launchd`) receives
  SIGKILL, which is the observed panic.
- The rootauth bypass worked: the boot passed `bsd_init` root authentication
  and reached the launchd exec attempt. The refusal is the missing external
  trust cache: the previous payload had `trust_cache_sha256 = null`. The
  UniXNU device records (`vermeer-qusno1`, `sirius`) document the identical
  launchd SIGKILL panic and attribute it to a payload built without a trust
  cache; the fix is to bundle the unchanged IPSW trust caches with
  `scripts/bundle-ipsw-trust.py` and pass the result through
  `package.sh --trust-cache`, which embeds it as `kernel.macho.trustcache`.
- From the local
  `F:/Porting-IOS/ipsw/iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw`
  (build identity `d22ap`, Erase), the profile components `StaticTrustCache`,
  `Cryptex1,SystemTrustCache` and `Cryptex1,AppTrustCache` resolve to IM4P
  files whose payloads are exact version-2 trust modules:
  `Firmware/087-86698-044.dmg.trustcache` (66,289 bytes IM4P, 66,264-byte
  module, 2,760 entries, sha256
  `63e01c03b31e1532a5581a24865490673f0b5c297b0199fe0095637c6100ef4b`),
  `Firmware/087-86593-047.dmg.trustcache` (1,511 bytes IM4P, 1,488-byte
  module, 61 entries, sha256
  `9cc478fe3525e2683b5b9ea1eea0851eaebebdab21d206556233400e59d2e361`) and
  `Firmware/087-86715-047.dmg.trustcache` (767 bytes IM4P, 744-byte module,
  30 entries, sha256
  `4e5fc21a171e7fc0e05698c83b9c080307e7cf57a3e88b09cfe0b4e135674067`).
  Bundling them in that order with
  `UniXNU/scripts/bundle-ipsw-trust.py` produced `m11q-trust.bundle` (68,512
  bytes, bundle sha256
  `2d97b2a4e114c7303f5521814b8ae67bb85c66e4628fefbb13fe38a3fdba555d`,
  entries `[2760, 61, 30]`, `modified: false`).
- `board.toml` now pins that bundle in `[payload]
  trust_cache_sha256 = ["2d97b2a4..."]`; the OS profile fetch list now also
  names `Cryptex1,SystemTrustCache` and `Cryptex1,AppTrustCache`; and the
  package workflow has a `trust cache bundle` step that fetches those three
  components, runs `bundle-ipsw-trust.py`, verifies the pinned sha256 and
  passes `--trust-cache` to `package.sh`.
- Rebuilt DEBUG image with the rootauth bypass plus trust cache:
  `debug-boot-trust.img` (64,055,296 bytes, sha256
  `1874a1f097d1d74e43277c53a3b0b3ca7e65ae7d89eb2e2d8eb870a0806352fa`;
  payload sha256
  `6ee5f1783109e9b67a209bccd827b03959546764843ada32648f50f58ef7cd76`;
  kernel sha256
  `616c6635fe4c8454f658979003b44c48cc4607a6545b0483e33edf4ba9afcc71`;
  payload-kernel sha256
  `fb34e5d16c7722d18c28051b198275389b80a508578e581e9920305aa96814dd`;
  ADT sha256
  `da82fe14bd0585afceef8256e704d2fd5e972e6fdb238313f9e7b680f0cf01ae`;
  `trust_cache_sha256` in `payload.json` is
  `2d97b2a4e114c7303f5521814b8ae67bb85c66e4628fefbb13fe38a3fdba555d`).
  The payload FAT volume contains
  `EFI/UniXNU/Payloads/kernel.macho.trustcache` (68,512 bytes; extracted sha256
  matches the bundle) and the ADT contains the `TrustCache` memory-map entry.
  The kernel still contains the `M11Q ROOT: unauthenticated root autherr=%d;
  continuing` string. Host `scripts/check-m11q.sh /root/m11q-ci/UniXNU` passed
  (5 components, 67 patches, 13 structured areas).
- This image has not been flashed yet: the phone is still on the launchd
  panic screen (not confirmed in TWRP). Next is to flash
  `debug-boot-trust.img` to internal `mmcblk0p62` when the user is in TWRP,
  verify the full readback, have the user reboot and photograph whether
  launchd starts or the next panic appears.

## SystemOS union mount (2027-01-02)

- `debug-boot-trust.img` was flashed from TWRP to internal `mmcblk0p62`
  (`adb exec-in`, `dd bs=2048 count=31277`, `sync`) with the full readback
  sha256 matching `1874a1f097d1d74e43277c53a3b0b3ca7e65ae7d89eb2e2d8eb870a0806352fa`;
  no reboot was issued. The user rebooted and photographed the console.
- The photo decodes to `process failed to start ... exit reason namespace 6
  subcode 0x1 description: Library not loaded: /usr/lib/libSystem.B.dylib`,
  with tried paths `no such file` and `no dyld cache`, referenced from
  `/sbin/launchd`. The trust cache therefore cleared the AMFI launchd exec
  refusal and the kernel reached dyld. On iOS 16 `libSystem.B.dylib` lives
  only in the SystemOS cryptex dyld shared cache; `NativeRamBlock` publishes
  the SystemOS SHNGROOT window (`96096B28-B6DC-4BC7-9D3A-2632A0FE53F1`) as an
  `IOMedia` volume, but nothing mounted or unioned it over `/`.
- Added the unverified DEBUG SystemOS composition modeled on marble:
  `package/m11q_unverified_root.cpp` provides `native_verified_block_root_authorized`
  (always 1) and `native_verified_block_volume_device` (finds the single
  `IOMedia` whose `UUID` matches and returns its `/dev/` node), both weak-link
  replacements for the owner policy; `scripts/build-m11q-storage.py` compiles
  and archives it into `libRamBlock.a`; `configs/m11q_defconfig` enables
  `CONFIG_XNU_OWNER_CACHE_MOUNT=y`, `CONFIG_XNU_OWNER_CACHE_UNVERIFIED=y`,
  `CONFIG_XNU_OWNER_CACHE_STARTUP=y`, `CONFIG_XNU_OWNER_UNION_SYSTEMOS=y`,
  `CONFIG_XNU_OWNER_CRYPTEX_FILES=n` and
  `CONFIG_XNU_OWNER_CACHE_VOLUME_UUID="96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"`.
  `patches/unixnu/0001-unverified-systemos-mount.patch` relaxes only the
  UniXNU build-script guard to accept `XNU_OWNER_CACHE_UNVERIFIED=1`, and the
  package workflow applies it before packaging. The offline
  `native_owner_cache_prepare()` in `patches/xnu/offline-owner-systemos-mount.patch`
  mounts the SystemOS APFS volume read-only with `MNT_UNION` at `/` before
  `/sbin/launchd`, verifies readonly/APFS/device/union and sets dyld flag 8;
  its failure panic now includes error, stage and device path:
  `SystemOS mount failed %d stage %d %s`.
- Local WSL2 DEBUG build produced `debug-boot-systemos.img` (64,055,296 bytes,
  sha256 `7005a18825574b8481947cf89fc5931ff72b3f13b2bb85acaa8ac0d0f92a256f`;
  payload sha256
  `3bdc1ba47842cae27392255cbc2822123b6dc9d1c1fdf8644e03b63f608a3aa0`;
  kernel sha256
  `8a090f4532ea970c6e311a33ce7c6dfa55186085e70b28d422fdbbcf79a8dac9`;
  payload-kernel sha256
  `2dabfbe7aae9e63f946f14706c35fc5ed80c65e348f96cba91d41502460e9502`;
  ADT sha256
  `73d4ef6adb7d31dc7706b276300724dbb2005723e6f73e2153608760866bef60`;
  `trust_cache_sha256` in `payload.json` is still
  `2d97b2a4e114c7303f5521814b8ae67bb85c66e4628fefbb13fe38a3fdba555d`;
  `kernel_args = "-v smp=1 debug=0x14e"`). Host checks confirm the kernel
  contains `SystemOS mount failed %d stage %d %s`, the SystemOS UUID and
  `native_verified_block_*` symbols, `m11q_unverified_root.o` (145,952 bytes)
  is in `libRamBlock.a` (507,344 bytes), and the prelink AMFI skip branch
  patch is still at `0xfffffff0046fe74c`; `scripts/check-patches.py` (22
  patches), `scripts/check-m11q.sh /root/m11q-ci/UniXNU` and
  `porting-record.py check` passed.
- This image has not been flashed yet. When the user is in TWRP, flash
  `debug-boot-systemos.img` to internal `mmcblk0p62` only, verify the full
  readback sha256, issue no reboot, then have the user reboot and photograph
  the next stage: either iOS/dyld progress or the
  `SystemOS mount failed` diagnostic panic.

## SystemOS union boot and vroot trace (2027-01-02)

- `debug-boot-systemos.img` (`7005a188...`) was flashed from TWRP to internal
  `mmcblk0p62` (`adb exec-in`, `dd bs=2048 count=31277`, `sync`) and the full
  readback sha256 matched; no reboot was issued. The user rebooted and
  photographed the console.
- The photo shows `disk3s1` SystemOS APFS mounted requested by `init (pid 1)`,
  the union mount completed without a `SystemOS mount failed` panic,
  `nx_volume_group_update ... role 0 Not a System or data volume`, then
  `load_init_program: attempting to load /usr/appleinternal/sbin/launchd.development`
  and `/sbin/launchd`, two `shared_region ... check_np ... vm_shared_region_start_address() failed`
  lines, and then a kernel panic:
  `panic(cpu 0 caller 0xfffffff007487c2c): vnode_rele_ext: vp ... usecount -ve : -1, v_tag = 0, v_type = 8, v_flag = 0x48001 @vfs_subr.c:2691`.
  The caller is the return address after `bl _panic` inside
  `vnode_rele_internal` (symbol at `0xfffffff0074878f0`), so the victim is a
  VROOT vnode that was already reclaimed (`VBAD`, `v_tag 0`) with zero
  usecount when released. Stackshot was incomplete.
- The working `reference/unixnu-daisy-ios16` logs show the same two
  `shared_region` lines as benign on first launchd exec, followed by a writable
  HFSX `/private/var` mount and seed before launchd reaches `hello`. m11q's
  `NativeRamBlock` exposes only read-only OS and SystemOS eMMC windows, so
  there is no writable `/private/var` or Data volume in this image.
- Added `patches/xnu/m11q-vroot-trace.patch` (appended to the iOS profile XNU
  series) for the next DEBUG build: it keeps a 12-entry ring buffer of
  VROOT/VBAD vnode releases, reclaims, SystemOS mount/root checks and
  `checkdirs` transitions, dumps the ring immediately before the
  `vnode_rele_internal` panic, prints owner pre/post/done and checkdirs states,
  and tightens the union check to require `rootvnode != original_os_root` and
  `mounted_root != original_os_root`.
- Local WSL2 DEBUG build produced `debug-boot-vroot-trace.img` (64,055,296
  bytes, sha256 `11388d04b3ed28a8b7f1e66c64abbf2163384cca3695f42dd80d8638c14e9a6e`;
  payload sha256
  `a3d4b2ebf764ac293a6c44f3c8e1d5e3cbb768910de5419aac2ad7232f296fc2`;
  kernel sha256
  `bfd37c9661ae4dad53a392a6f31c81ec582594af7465926a3c58649c6ab78282`;
  payload-kernel sha256
  `2cc9c173004c7736c89d549a51ec0e139d1d94d8b080ad896f9774a26a234f4c`;
  ADT sha256
  `cfaab043a77277ee2064d146c97eadb191530d20cf2d9d6498596ad1bba26a3b`;
  `trust_cache_sha256` is still
  `2d97b2a4e114c7303f5521814b8ae67bb85c66e4628fefbb13fe38a3fdba555d`;
  `kernel_args = "-v smp=1 debug=0x14e"`). The kernel contains the
  `M11QDBG` trace strings and symbols. This image has not been flashed yet.
