#!/usr/bin/env python3
"""Run XnuPrelink with the iOS 16.7.16 Libm literal pool known.

`kits/XnuPrelink/emit_prelink.py` scans every selected module's __TEXT_EXEC
for words that decode as PC-relative instructions targeting outside the
selected modules. It refuses on unknowns because it cannot tell a packed data
table from real code. That catalogue is per kernelcache; the m11q IPSW's
`com.apple.kec.Libm` keeps a coefficient table in __TEXT_EXEC that previous
catalogues do not cover.

This adapter adds only that table, after checking it sits between functions in
the original kernelcache and matches the measured SHA-256, then runs the kit
tool unchanged. It does not weaken instruction_inventory's safety test.

After the prelink writes its candidate, it applies one device-specific patch
inside the prelinked AppleMobileFileIntegrity code: the "booted in a VM" check
in ConfigurationSettings is made unconditional so AMFI skips the ApplePMGRNub
service lookup that panics as "AMFI: No PMGR?" on boards without Apple PMGR.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KIT = ROOT / 'kits/XnuPrelink'

# com.apple.kec.Libm __TEXT_EXEC coefficient table in the pinned
# iOS 16.7.16 (20H392) iPhone10,3 kernelcache (sha256 2ec297ba...).
LIBM_POOL_VA = 0xFFFFFFF005B8C054
LIBM_POOL_SIZE = 0x4CC
LIBM_POOL_SHA256 = '73df5b757c53532583e3686b7d93df11ec1f5dd8c201d05502654a7812cc385f'

RET = 0xD65F03C0
PROLOGUE_PAIR = (0xA9BF7BFD, 0x910003FD)  # stp x29, x30, [sp, #-16]! ; mov x29, sp

# AppleMobileFileIntegrity ConfigurationSettings developer-mode setup: the byte
# at 0xfffffff005cb67ad says "booted in a VM"; when set, the code skips
# waitForMatchingService("ApplePMGRNub") + the property read and jumps straight
# to 0xfffffff0046fe7d8. On m11q that service never exists, so the original
# lookup panics at ConfigurationSettings.cpp:152. Turn the conditional branch
# into an unconditional one to follow the VM path.
AMFI_PMGR_SKIP_VA = 0xFFFFFFF0046FE74C
AMFI_PMGR_SKIP_ORIGINAL = 0x35000468  # cbnz w8, 0xfffffff0046fe7d8
AMFI_PMGR_SKIP_PATCH = 0x14000023     # b 0xfffffff0046fe7d8


def patch_amfi_pmgr(output: Path, np) -> None:
    data = bytearray(output.read_bytes())
    image = np.macho(bytes(data))
    offset = np.backed_offset(image['segments'], AMFI_PMGR_SKIP_VA, 4, len(data))
    word, = struct.unpack_from('<I', data, offset)
    if word != AMFI_PMGR_SKIP_ORIGINAL:
        fail(f'AMFI skip branch at {AMFI_PMGR_SKIP_VA:#x} is {word:#010x}, '
             f'expected {AMFI_PMGR_SKIP_ORIGINAL:#010x}')
    struct.pack_into('<I', data, offset, AMFI_PMGR_SKIP_PATCH)
    output.write_bytes(data)
    report_path = output.with_suffix('.json')
    if report_path.is_file():
        report = json.loads(report_path.read_text())
        report['candidate_sha256'] = hashlib.sha256(data).hexdigest()
        report['m11q_post_prelink_patches'] = [{
            'va': f'{AMFI_PMGR_SKIP_VA:#x}',
            'original': f'{AMFI_PMGR_SKIP_ORIGINAL:#010x}',
            'patched': f'{AMFI_PMGR_SKIP_PATCH:#010x}',
            'purpose': 'AMFI ConfigurationSettings skips missing ApplePMGRNub lookup like the VM path',
        }]
        report_path.write_text(json.dumps(report, indent=2) + '\n')
    print(f'emit-prelink-m11q: AMFI PMGR skip branch at {AMFI_PMGR_SKIP_VA:#x} patched to {AMFI_PMGR_SKIP_PATCH:#010x}')


def fail(message: str) -> None:
    raise SystemExit('emit-prelink-m11q: ' + message)


def load_kit():
    if not (KIT / 'emit_prelink.py').is_file():
        fail(f'{KIT}/emit_prelink.py missing; run "unixnu tree" first')
    sys.path.insert(0, str(KIT))
    spec = importlib.util.spec_from_file_location('emit_prelink', KIT / 'emit_prelink.py')
    if spec is None or spec.loader is None:
        fail(f'cannot load {KIT}/emit_prelink.py')
    module = importlib.util.module_from_spec(spec)
    sys.modules['emit_prelink'] = module
    spec.loader.exec_module(module)
    return module


def verify_pool(original: bytes, np) -> str:
    image = np.macho(original)
    segments = image['segments']

    def read(address: int, length: int) -> bytes:
        offset = np.backed_offset(segments, address, length, len(original))
        return original[offset:offset + length]

    pool = read(LIBM_POOL_VA, LIBM_POOL_SIZE)
    digest = hashlib.sha256(pool).hexdigest()
    if digest != LIBM_POOL_SHA256:
        fail(f'the Libm pool at {LIBM_POOL_VA:#x} hashes to {digest}, expected {LIBM_POOL_SHA256}; '
             'this is not the pinned iOS 16.7.16 kernelcache')

    # The word before the table must be the preceding function's ret, and the
    # two words after it must open the next function. Otherwise the range may
    # contain code and must not be excluded from the instruction scan.
    before, = struct.unpack('<I', read(LIBM_POOL_VA - 4, 4))
    if before != RET:
        fail(f'{LIBM_POOL_VA - 4:#x} is {before:#010x}, not the ret ending the preceding function')
    prologue = struct.unpack('<2I', read(LIBM_POOL_VA + LIBM_POOL_SIZE, 8))
    if prologue != PROLOGUE_PAIR:
        fail(f'{LIBM_POOL_VA + LIBM_POOL_SIZE:#x} is {prologue}, not the next function prologue')

    for offset in range(0, len(pool), 4):
        word, = struct.unpack_from('<I', pool, offset)
        if word == RET:
            fail(f'{LIBM_POOL_VA + offset:#x} is a ret inside the literal pool')
        if word & 0xFFE07FFF == 0xA9A07BFD:
            fail(f'{LIBM_POOL_VA + offset:#x} is a frame prologue inside the literal pool')
    return pool[:16].hex()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--prelinked', type=Path, required=True,
                        help='the original kernelcache, to verify the literal pool against')
    parser.add_argument('--output', type=Path,
                        help='candidate kernel.macho to post-process after prelink')
    args, _ = parser.parse_known_args()

    emit = load_kit()
    np = sys.modules['native_prelink']
    if not args.prelinked.is_file():
        fail(f'{args.prelinked} missing')
    prefix = verify_pool(args.prelinked.read_bytes(), np)

    emit.MATH_LITERAL_POOLS = (*emit.MATH_LITERAL_POOLS,
                               (prefix, LIBM_POOL_SIZE, LIBM_POOL_SHA256))
    print(f'emit-prelink-m11q: Libm literal pool {LIBM_POOL_VA:#x}+{LIBM_POOL_SIZE:#x} verified and known')
    emit.main()
    if args.output is None:
        fail('--output missing')
    patch_amfi_pmgr(args.output, np)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
