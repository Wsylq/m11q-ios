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
- `debug-boot-loop2-markers.img` (sha256
  `4ac307516c1b06de39105c8763e3db908d6f75348e17aae28ab0611265f546bb`)
  showed bands 5-9 yellow, band 10 dark, bands 11-12 yellow, band 13 dark,
  band 14 yellow, band 15 dark: the security-extension `LOID(const char*)`
  call returned and the loop advanced; interior 7-arg LOID markers were
  polluted by earlier `readStartupExtensions` loads (Libm/corecrypto).
- `debug-boot-loop3-markers.img` (sha256
  `6d6106f34bc38d3ce35e8bbe6189e713fec8cf2f0e6b862124b62356202fc71b`,
  flashed 2026-12-29, readback matched) added `reach` markers on the
  synchronous-exception (`_fleh_synchronous`/`_sleh_synchronous`) and IRQ
  (`_fleh_irq`/`_sleh_irq`) entry paths. Result: bands 5-6 yellow, bands
  7-15 dark. The boot reached `_InitIOKit` setup and then took a synchronous
  exception; no IRQ handler entry occurred and nothing after the
  security-extension LOID return was reached. The stop is an intermittent
  synchronous fault, not an assert.
- The 24 bpp text console works on the phone (image
  `debug-boot-console.img`, sha256
  `532195fc8b64fd4ffe942d19a2abd91dde4befb6974c9c0bcfafe2da60a56359`,
  flashed 2026-12-30, readback matched): the photo shows kernel panic text on
  the 720x1560 framebuffer, rendered as a paniclog tail (`Please go to
  https://panic.apple.com to report this panic`, `Panicked task`,
  `Panicked thread`, register/backtrace lines). The glyphs look doubled in
  the photo. The top of the dump, including the `panic(...)` header and the
  faulting `pc`/`lr`/`far`, has scrolled off the 97-row console.
- `patches/xnu/panic-string-repeat.patch` (device series, after
  `video-console-24bpp.patch`) appends the panic string (`panic(cpu ... caller
  ...)` and `debugger_panic_str`) again after the paniclog footer so the
  reason and register dump from `panic_with_thread_kernel_state` stay on the
  bottom of the screen. The DEBUG image `debug-boot-panic-repeat.img` (sha256
  `2b8e254f713e142b37fffaa6a42455332816d91abeb7b2778cc8cfc58601df7a`,
  payload sha `12aed2f3...`, flashed 2026-12-30, readback matched) shows on
  the phone: `panic(cpu 0 caller 0xfffffff0046e9f60): "failed to get
  mix-n-match policy: 2"` (not an exception; the repeated string made the
  reason visible).
- Disassembly of the prelinked `com.apple.security.AppleImage4` pmap runtime
  init (`0x46e98cc`) shows it branches on `SecureDTIsLockedDown()`: when true
  it reads the policy from `/chosen` (`mix-n-match-prevention-status`,
  `boot-manifest-hash`, and `/chosen/manifest-properties` `BNCH`/`love`).
  BCM2837 defines neither KTRR nor CTRR, so the stock function returned false
  and Image4 took the DT-less policy path, whose getter returned 2 (missing).
  The generated ADT also lacked those `/chosen` properties.
- `patches/xnu/dt-lockdown-after-vm-init.patch` (device series, after
  `panic-string-repeat.patch`) makes `SecureDTIsLockedDown()` return a flag
  set by `SecureDTSetLockedDownAfterVMInit()` immediately after
  `arm_vm_physmap_init(args)` in `osfmk/arm64/arm_vm_init.c`, so the early
  EXTRADATA/TrustCache and physmap sliding decisions still see false. The
  local UniXNU copy of `scripts/unixnu/devicetree.py` was extended to accept
  child nodes under `[adt.chosen]`; the OS profile now sets
  `effective-security-mode-ap`, `internal-use-only-unit`, `research-enabled`,
  `mix-n-match-prevention-status = 0`, `engineering-use-only-unit`,
  `factory-prerelease-global-trust`, `board-id = 6`, a 48-byte zero
  `boot-manifest-hash` and `/chosen/manifest-properties` `BNCH` (48 zero
  bytes). New DEBUG image `debug-boot-dtlockdown.img` (sha256
  `f86c0cf245082bafe076ba80f5537fa6a43492f3fb7ee177cf8d808609f4b7a4`,
  payload sha `dcf8e113e904fe5751675d5814732c45d64a8b50beac3c0fa4a22eed960ae8b7`,
  kernel sha `cab7adc9cc7ed49942679519dee345242b472f1803264597b811a19dc94c610a`,
  ADT sha `76324fb5628b0bf852e32ef875d47f6027a928f0a5ca9aa2888c285b07cd59e7`)
  is built and awaits a TWRP flash. iOS UI has not appeared.
- `debug-boot-dtlockdown.img` was flashed on 2026-12-30; the mix-n-match
  policy panic is gone. The phone now shows `panic(cpu 0 caller
  0xfffffff0073fae90): Undefined kernel instruction: pc=0xfffffff...
  instr=0 @sleh.c:950`, reached via `_fleh_synchronous` (lr
  `0xfffffff0073f95a4`) -> `_sleh_synchronous` (lr `0xfffffff0073f9e44`) ->
  `_handle_uncategorized` (lr `0xfffffff0073fae90`). `instr = 0` is
  ambiguous: either a real `udf #0` at one of the known sites
  (`0x73f9734`/`0x73f9768` fleh_irq/fiq, `0x73f9a00` preempt_underflow,
  `0x73f9a44` preempt_count_notzero, `0x7402cc8` `_update_mdscr`,
  `0x7402d84` `_set_tcr`, `0x7403150` `_fill32_nt`, `0x785b85c`
  `_machine_exception`, `0x785bae4` `_os_cpu_in_cksum_mbuf`, `0x73ec84c`/
  `0x73ecebc` checkpoint) or a failing `COPYIN` from an unmapped pc.
- `patches/xnu/undef-instr-diag.patch` (device series, after
  `dt-lockdown-after-vm-init.patch`) prints the saved state as photo-friendly
  short lines `UndefI` / `pc=` / `lr=` / `sp=` / `fp=` / `instr= x0= x1=` /
  `spsr=` instead of `%p` symbols. `debug-boot-undefdiag.img` was flashed on
  2026-12-30 (sha256
  `2f4571df211c09e3ac1078b1dc9f380281efca726cdf9516984c3f30f102f635`,
  payload sha `c11baeeff7decdd4d3e7e3950dbdbb098531100ea270bbc641c58809178c07f5`,
  kernel sha `0b27fdcfc7e1ffa16616be13b79ae75d263642cf2090e90dbce84e1f84da3d3e`,
  readback matched) and the phone shows `pc=fffffff0_04a80038`,
  `lr=fffffff0_0799dda0`, `x1=fffffff0_07aa25a8`, `instr=0`.
- The UndefI is at the `NativeAES` IOAESAccelerator C2 call (`bl` at
  `0x799dd9c`, `lr` `0x799dda0`). The recorded bindings
  `scripts/data/native-aes-original-bindings.S` held absolute addresses from a
  different kernelcache (`f18b4df8...`), so the call landed in a zero hole at
  candidate `0xfffffff004a80038` inside `__PLK_TEXT_EXEC`. For the m11q pinned
  kernelcache (`2ec297ba...`) the IOCrypto module is at original
  `0xfffffff0056d9000` / candidate slid `0xfffffff0046d9000`; the 22 bindings
  were re-derived from the kext Mach-O and its 181-slot IOAESAccelerator vtable
  (`0xfffffff006ca89f8` original / `0xfffffff005ca89f8` slid), with C2
  `0xfffffff0046d9038`, D2 `0xfffffff0046d9078`, D1 `0xfffffff0046d907c`,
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
  `0xfffffff0046da420`, gMetaClass `0xfffffff006a11050` (the edit currently
  lives in the local UniXNU checkout and build tree, not in this repository; the
  build still uses the recorded `.S` fallback because no
  `aes-interface-audit.json` exists). Rebuilt
  `debug-boot-aesfix.img` (sha256
  `de016f11b354603e32347a53720dc7a5b6bc45403b78b007caae22c4a8439628`,
  payload sha `6780c2f1db176ee802802d7831b42964b54f3aa0b8b9a9be8f28e86c266bb4b7`,
  kernel sha `f6d6cdd33af6dc2c50fd1afb24ddc923d316b11fdf3ce59988349e9fb8bd3797`)
  has all six native branches into the IOCrypto module landing on valid function
  starts and no stale `0x4a80xxx` targets. Flashing it from TWRP (internal
  `mmcblk0p62`, readback matched) cleared the undefined-instruction panic; the
  phone now shows `panic(cpu 1 caller 0xfffffff0046ef62c): "performAES:
  0xe00002c7"`. The caller is AppleImage4's `performAES` wrapper (`0x46ef3e0`)
  in its nonce-manager init loop (`0x46ed9ec`, 11 domain entries at candidate
  `0xfffffff005caef20`, each with key selector `0x8a4` at `+56`). The wrapper
  calls vtable slot `+0x550` of the `IOAESAccelerator` service with
  `IOAESKeyData{bits=128, bytes=0, selector=0x8a4}`, zero IV, `IOAESEncrypt`,
  16 bytes; the matched service is UniXNU `NativeAES`, which returned
  `kIOReturnUnsupported` for any nonzero selector.
- `drivers/SoftwareAES/NativeAES.cpp` in the local pinned UniXNU checkout now
  accepts selector `0x8a4` (`isKeySupported` and `performAES`) using a fixed
  128-bit software key (ASCII `m11q-img4-aeskey`); selector 0 raw keys are
  unchanged and all other nonzero selectors (including the KAT's `2001`) still
  return `kIOReturnUnsupported`. The KAT also runs AES-128-CBC of 16 zero bytes
  with selector `0x8a4` and checks `414be3fb5a4da84b4c999a249f5bc403`. Rebuilt
  DEBUG image `debug-boot-aeskey.img` (sha256
  `e1cbd04ee4eb0d4ada219ed57f6b3262152d5372532ada30989f55bb90dc5883`,
  64,055,296 bytes; payload sha
  `99a2c350fe1b02f1f41b80efd8b5cbb291e8be1dbb6a79290eb13d705e7a5fe7`,
  kernel sha `25e2cc8780b81a4765ba04534968d5643e4fe58bbcafc01ab80feb347f99986f`)
  was verified on the host (`isKeySupported(0)`/`(0x8a4)` true,
  `performAES` at `0xfffffff00799e5e0`, vtable slot
  `0xfffffff0071fa6e8`) and awaits a TWRP flash. iOS UI has not appeared.

## Read-only eMMC storage milestone (2027-01-01)

- Device-verified on stock Android userdata: the clean image
  `debug-boot-emmc.img` (64,055,296 bytes, sha256
  `2c9f6c6b95223c6e9dd12884dbcabe94fc38659010e242a8647e501c6b03a078`;
  payload `bfbff0f7...`, kernel `f3b50802...`, payload kernel `754b3365...`,
  ADT `7d139053...`) at device commit `f6a82bd` was flashed via TWRP to
  internal `mmcblk0p62` (readback matched) and reached the same root mount
  panic `@IOKitBSDInit.cpp:971` (caller `0xfffffff00795bdf0`).
- Diagnostic image `debug-boot-emmc-diag.img` (sha256
  `b117b2644d8e9f12d86504851658c6786b78ee4600e1ff7c0c50660ead8e0c82`)
  panicked on the missing SHNGROOT header and the phone photo shows
  `M11Q MMC DIAG part=0xb41800 nsect=110340056 fs=F2FS dma=1 magic=00000000`
  at caller `0xfffffff0079ab9f0` in `_m11q_mmc_open_window`. This confirms
  SDCC1 init, 8-bit high-speed 50 MHz, ADMA2 reads, GPT `userdata`, stock
  F2FS signature, and no SHNGROOT header. The temporary diagnostic panic was
  removed and clean source restored.
- `CONFIG_XNU_NATIVE_RAM_BLOCK=y` selects `build/ram-block/libRamBlock.a`:
  `package/m11q_emmc.c` (read-only SDCC1 eMMC, GPT `userdata`, SHNGROOT
  windows, ADMA2/PIO, no write API), `package/NativeRamBlock.cpp` (OS and
  SystemOS read-only `IOMedia` volumes), `package/m11q_ramblock_weak.c`
  (weak defaults for the optional UFS store hooks), and
  `package/storage-bindings.json` (190-slot IOBlockStorageDevice vtable,
  176 kernel-bound slots; archive log binds 11 IOStorageFamily imports).
- `[payload.adt]` has `packed_data_ramdisk = false` and
  `root_match_volume_uuid = "DADD93F8-DBBF-4B17-A1DF-0F11E64172F7"`; the
  payload contains `/chosen/root-matching` and a memory-map with no RAM disk.
- Mounting an actual root volume requires a SHNGROOT userdata image, built
  and flashed only after explicit approval and a verified `userdata` backup
  (internal `mmcblk0p78`, never `mmcblk1*` or EFS).

## Root mount and root-authentication bypass (2027-01-02)

- The user rebooted the phone with the flashed SHNGROOT `userdata-root.img`
  (`2c2aca3f...`) and clean `debug-boot-emmc.img` (`2c9f6c6b...`) and
  photographed the console. The decoded panic is
  `panic(cpu 0 caller 0xfffffff0076c34fc): rootvp not authenticated after
  mounting @bsd_init.c:1068`: `_bsd_init` has already returned from
  `vfs_mountroot()`/`VFS_ROOT()`, so `NativeRamBlock` published the OS root
  window and APFS mounted it, but `FSIOC_KERNEL_ROOTAUTH` returned nonzero
  because the restore volume is not Apple-sealed/personalized. The caller is
  the return address after `bl _panic` at `0xfffffff0076c34f8` in
  `_bsd_init` (`0xfffffff0076c2a60..0xfffffff0076c34fc`); the rootauth panic
  string is at `0xfffffff0070c609e`.
- Added `patches/xnu/root-auth-bringup.patch` (in profile XNU series) to
  replace that panic with `printf("M11Q ROOT: unauthenticated root
  autherr=%d; continuing\n", autherr);` for DEBUG bring-up. Local WSL2 build
  produced `debug-boot-rootauth.img` (64,055,296 bytes, sha256
  `f77d4364cea2bd16c003b4cdc833bf625de871012a1e725f3eb260887bd97200`;
  payload `bb8db704...`, kernel `2991dd76...`, payload-kernel `063e8fcd...`,
  ADT `7a00a54f...`), host-verified to contain the new string;
  `scripts/check-m11q.sh /root/m11q-ci/UniXNU` passed (5 components, 67
  patches). The image was flashed via TWRP to internal `mmcblk0p62`
  (`adb exec-in`, `dd bs=2048 count=31277`, `sync`) on 2027-01-02 and full
  readback sha256 matched `f77d4364...`; no reboot was issued.
- The user rebooted with that image and photographed the console. The photo
  decodes to `panic(cpu 3 caller ...): unexpected SIGKILL of launchd with
  reason -- namespace 9 code 0x8 description none`: namespace 9 is
  `OS_REASON_EXEC` and code 8 is `EXEC_EXIT_REASON_SECURITY_POLICY`, so the
  boot passed the rootauth bypass and AMFI refused the launchd exec. The
  previous payload had no trust cache (`trust_cache_sha256 = null`).
- Bundled the unchanged version-2 IPSW trust caches (`StaticTrustCache`
  first, then `Cryptex1,SystemTrustCache` and `Cryptex1,AppTrustCache`) with
  `UniXNU/scripts/bundle-ipsw-trust.py` into `m11q-trust.bundle` (68,512
  bytes, sha256
  `2d97b2a4e114c7303f5521814b8ae67bb85c66e4628fefbb13fe38a3fdba555d`, entries
  `[2760, 61, 30]`, `modified: false`). `board.toml` pins the bundle in
  `[payload] trust_cache_sha256`; the OS profile fetch list names the two
  Cryptex caches; the package workflow builds and verifies the bundle and
  passes `--trust-cache`.
- Rebuilt DEBUG image `debug-boot-trust.img` (64,055,296 bytes, sha256
  `1874a1f097d1d74e43277c53a3b0b3ca7e65ae7d89eb2e2d8eb870a0806352fa`;
  payload `6ee5f178...`, kernel `616c6635...`, payload-kernel `fb34e5d1...`,
  ADT `da82fe14...`). `payload.json` `trust_cache_sha256` matches the bundle,
  the payload contains `EFI/UniXNU/Payloads/kernel.macho.trustcache` with the
  same sha256, the ADT has the `TrustCache` memory-map entry, and the kernel
  still contains the `M11Q ROOT` string. Host `scripts/check-m11q.sh
  /root/m11q-ci/UniXNU` passed (5 components, 67 patches, 13 areas). This
  image was then flashed from TWRP to internal `mmcblk0p62` with the full
  readback sha256 matching; no reboot was issued. iOS UI has not appeared.

## SystemOS union mount (2027-01-02)

- The user rebooted with `debug-boot-trust.img`. The phone photo decodes to
  `process failed to start ... exit reason namespace 6 subcode 0x1
  description: Library not loaded: /usr/lib/libSystem.B.dylib`, tried paths
  `no such file` and `no dyld cache`, referenced from `/sbin/launchd`. The
  trust cache cleared the AMFI launchd refusal and the kernel reached dyld.
  iOS 16 keeps `libSystem.B.dylib` only in the SystemOS cryptex dyld shared
  cache, and the SystemOS `IOMedia` volume was never mounted or unioned
  over `/`.
- Implemented the unverified DEBUG SystemOS composition:
  - `package/m11q_unverified_root.cpp`: reports root windows authorized and
    resolves the SystemOS APFS volume by UUID
    `96096B28-B6DC-4BC7-9D3A-2632A0FE53F1` through `IOService` matching;
    compiled into `libRamBlock.a` by `scripts/build-m11q-storage.py`.
  - `configs/m11q_defconfig`: `CONFIG_XNU_OWNER_CACHE_MOUNT=y`,
    `CONFIG_XNU_OWNER_CACHE_UNVERIFIED=y`, `CONFIG_XNU_OWNER_CACHE_STARTUP=y`,
    `CONFIG_XNU_OWNER_UNION_SYSTEMOS=y`, `CONFIG_XNU_OWNER_CRYPTEX_FILES=n`,
    `CONFIG_XNU_OWNER_CACHE_VOLUME_UUID="96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"`.
  - `patches/unixnu/0001-unverified-systemos-mount.patch`: relaxes only the
    UniXNU build-script guard for `XNU_OWNER_CACHE_UNVERIFIED=1`; the package
    workflow applies it before packaging.
  - `patches/xnu/offline-owner-systemos-mount.patch`: its mount-failure panic
    now prints `SystemOS mount failed %d stage %d %s` (error, stage, device
    path).
- Local WSL2 DEBUG build produced `debug-boot-systemos.img` (64,055,296
  bytes, sha256
  `7005a18825574b8481947cf89fc5931ff72b3f13b2bb85acaa8ac0d0f92a256f`;
  payload `3bdc1ba4...`, kernel `8a090f45...`, payload-kernel `2dabfbe7...`,
  ADT `73d4ef6a...`; `payload.json` keeps `trust_cache_sha256` `2d97b2a4...`
  and `kernel_args = "-v smp=1 debug=0x14e"`). Host checks confirmed the
  kernel strings/symbols for the SystemOS mount and UUID, the archive
  contains `m11q_unverified_root.o`, and `scripts/check-patches.py` (22
  patches), `scripts/check-m11q.sh /root/m11q-ci/UniXNU` and
  `porting-record.py check` passed. This image has not been flashed yet.

## SystemOS union boot and vroot trace (2027-01-02)

- `debug-boot-systemos.img` (`7005a188...`) was flashed from TWRP to internal
  `mmcblk0p62` (`adb exec-in`, `dd bs=2048 count=31277`, `sync`); the full
  readback sha256 matched and no reboot was issued. After the user rebooted,
  the console photo shows the SystemOS `disk3s1` APFS volume mounted requested
  by `init (pid 1)`, the union completed without a `SystemOS mount failed`
  panic, `nx_volume_group_update ... role 0 Not a System or data volume`, the
  two `/sbin/launchd` load attempts, two `shared_region ... check_np ...
  vm_shared_region_start_address() failed` lines, and then
  `panic(cpu 0 caller 0xfffffff007487c2c): vnode_rele_ext: vp ... usecount -ve
  : -1, v_tag = 0, v_type = 8, v_flag = 0x48001 @vfs_subr.c:2691`.
- The caller is the return after `bl _panic` in `vnode_rele_internal`
  (`0xfffffff0074878f0`); the victim is a VROOT vnode already reclaimed
  (`VBAD`, `v_tag 0`) with zero usecount when released. Stackshot was
  incomplete. The working `reference/unixnu-daisy-ios16` logs show the same
  `shared_region` lines are benign and that daisy mounts a writable HFSX
  `/private/var` before launchd reaches `hello`; m11q has no writable
  `/private/var` or Data volume.
- `patches/xnu/m11q-vroot-trace.patch` (last in the iOS profile series) adds
  a 12-entry ring buffer of VROOT/VBAD vnode releases, reclaims, owner
  mount/root checks and `checkdirs` transitions, dumps it just before the
  `vnode_rele_internal` panic, prints owner pre/post/done and checkdirs
  states, and requires `rootvnode != original_os_root` /
  `mounted_root != original_os_root` for the union. Local WSL2 DEBUG build
  produced `debug-boot-vroot-trace.img` (64,055,296 bytes, sha256
  `11388d04b3ed28a8b7f1e66c64abbf2163384cca3695f42dd80d8638c14e9a6e`;
  payload `a3d4b2eb...`, kernel `bfd37c96...`, payload-kernel `2cc9c173...`,
  ADT `cfaab043...`; `trust_cache_sha256` `2d97b2a4...`). The kernel contains
  the `M11QDBG` strings; this image has not been flashed yet.

## Immediate sequence

1. Both repositories are pushed (no AI attribution). The latest device commits
   are `871a817` ("Pin IPSW trust caches for the m11q payload"), `5b40588`
   ("Build the trust cache bundle in the package workflow"), `f92b7eb`
   (record update for the launchd finding) and `bedae9f` ("Mount the SystemOS
   cryptex over root for DEBUG bring-up"); the vroot trace build and record
   update follow this commit.
2. The phone currently has the SHNGROOT `userdata-root.img`
   (`2c2aca3f...`) and `debug-boot-systemos.img` (`7005a188...`) flashed and is
   on the `vnode_rele_ext` panic screen; it is not confirmed in TWRP. The
   verified internal `userdata` backup is
   `F:/Porting-IOS/work/m11q-userdata/userdata-stock-backup.img.gz`
   (`eade5323...`, raw `9493357b...`, 56,494,108,672 bytes). No microSD or EFS
   was written.
3. When the user is in TWRP, flash `debug-boot-vroot-trace.img`
   (`11388d04...`) to internal `mmcblk0p62` only (`adb exec-in`,
   `dd bs=2048 count=31277`, `sync`), verify the full readback sha256, issue
   no reboot, then have the user reboot and photograph the panic screen so
   the `M11QDBG H...` ring entries are readable. A later proper fix is
   owner-signed VerifiedRoot policies rather than the debug bypass.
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
- Samsung ABL has no `fastboot boot`; flashing goes through TWRP
  `dd` to the internal `boot` partition only, with a verified backup and a
  readback hash check.

## Open questions

- Final `owned_memory_size`: `0x60000000` proposed, `0x68000000` alternative.
- `HAS_PSCI_MEMPROTECT_FAILING_ERRATA`, `PcdClusterCount` and exact
  `TzAppsRegnAddr/Size` values are unverified for this SDM450.
- SimpleFbDxe stride assumption (width x 4 = 2880) versus live fb0 stride 2944.
- What synchronous exception is taken after `_InitIOKit` setup (the 24 bpp
  console photo shows an XNU paniclog; the panic-string-repeat image should
  name the faulting registers).
- Flashing `debug-boot-aeskey.img` (internal `mmcblk0p62`, readback
  matched) cleared the `performAES: 0xe00002c7` panic; the phone photo
  shows `panic(cpu 2 caller 0xfffffff0047176a0): "AMFI: No PMGR?\n"
  @ConfigurationSettings.cpp:152`. AMFI's developer-mode setup at
  `0xfffffff0046fe730` loads the booted-in-VM byte `[0xfffffff005cb67ad]`
  (zero in the pinned kernelcache); at `0xfffffff0046fe74c` it does
  `cbnz w8, 0xfffffff0046fe7d8` to skip the `ApplePMGRNub` lookup and go
  to the VM path, but a zero byte makes it look up a service m11q lacks
  and panic at line 152.
- `scripts/emit-prelink-m11q.py` now post-processes the prelinked
  candidate: `patch_amfi_pmgr()` verifies `0x35000468` at
  `0xfffffff0046fe74c` and writes `0x14000023` (`b 0xfffffff0046fe7d8`),
  updates `candidate_sha256` and adds `m11q_post_prelink_patches` to the
  prelink report. Rebuilt DEBUG image `debug-boot-amfipmgr.img` (sha256
  `a1f533847317f6933ac1e9c919323f8cad4bfa732b22440a7c02d33f5f6e74b4`,
  64,055,296 bytes; payload sha
  `80631a4ccf78a76e9cb2a94f91e2d5c6f216706df4c0dac8e8e8b912531b769b`;
  kernel sha
  `7098f61512bef2203e5ed15a8d9dc7b1b78e5870d2dbf446f59004e9d3f61b19`)
  was host-verified (patched word at `__PLK_TEXT_EXEC` offset `0x19ee74c`,
  report sha matches); flashed via TWRP to internal `mmcblk0p62`
  (`bs=2048 count=31277`, readback matched) 2027-01-01. The phone photo shows
`panic(cpu 0 caller 0xfffffff007953df0): "Failed to mount root device"
@IOKitBSDInit.cpp:971`: AMFI passed and XNU reached `_IOFindBSDRoot`/`bsd_init`,
where it times out because no block/root storage driver publishes an `IOMedia`
root volume. iOS UI has not appeared.
