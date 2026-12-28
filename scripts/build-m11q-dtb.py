#!/usr/bin/env python3
"""Compile dts/m11q-boot.dts into the build tree for the boot image.

Run by "unixnu build firmware" as a [firmware] preflight script: the working
directory is the assembled build tree, so the output lands at
<tree>/dts/m11q-boot.dtb, which is what [bootimg] dtb names.

usage (the driver sets both variables):
    UNIXNU_DEVICE=<device repo> python3 scripts/build-m11q-dtb.py
"""
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE = 1
FDT_END_NODE = 2
FDT_PROP = 3
FDT_NOP = 4
FDT_END = 9

EXPECTED_ROOT = {
    'qcom,msm-id': struct.pack('>II', 0x152, 0x0),
    'qcom,board-id': struct.pack('>II', 0x0B, 0xF6),
    'qcom,pmic-id': struct.pack('>IIII', 0x16, 0x25, 0x0, 0x0),
}


def cstring(blob, offset, limit):
    end = blob.find(b'\0', offset, limit)
    if end < 0:
        sys.exit('build-m11q-dtb: unterminated string in FDT')
    return blob[offset:end].decode('ascii'), end + 1


def parse_fdt(path):
    blob = path.read_bytes()
    if len(blob) < 40:
        sys.exit(f'build-m11q-dtb: {path} is too small for an FDT')
    (magic, totalsize, off_struct, off_strings, _off_rsvmap, _version,
     _last_comp, _cpuid, size_strings, size_struct) = struct.unpack('>10I', blob[:40])
    if magic != FDT_MAGIC:
        sys.exit(f'build-m11q-dtb: {path} has bad FDT magic 0x{magic:08x}')
    if totalsize != len(blob):
        sys.exit(f'build-m11q-dtb: {path} size {len(blob)} != totalsize {totalsize}')
    if (off_struct + size_struct > len(blob) or off_strings + size_strings > len(blob)
            or off_struct % 4 != 0):
        sys.exit(f'build-m11q-dtb: {path} has invalid FDT block ranges')

    strings_end = off_strings + size_strings
    pos = off_struct
    end = off_struct + size_struct
    stack = []
    nodes = {}
    while pos + 4 <= end:
        token = struct.unpack('>I', blob[pos:pos + 4])[0]
        pos += 4
        if token == FDT_BEGIN_NODE:
            name, pos = cstring(blob, pos, end)
            pos = (pos + 3) & ~3
            path = '/' if not stack else (
                f'/{name}' if stack[-1] == '/' else f'{stack[-1]}/{name}')
            stack.append(path)
            nodes[path] = {}
        elif token == FDT_END_NODE:
            if not stack:
                sys.exit(f'build-m11q-dtb: {path} has an unmatched FDT_END_NODE')
            stack.pop()
        elif token == FDT_PROP:
            if not stack or pos + 8 > end:
                sys.exit(f'build-m11q-dtb: {path} has a malformed FDT_PROP')
            length, nameoff = struct.unpack('>II', blob[pos:pos + 8])
            pos += 8
            if nameoff >= size_strings or pos + length > end:
                sys.exit(f'build-m11q-dtb: {path} has an invalid FDT property')
            name, _ = cstring(blob, off_strings + nameoff, strings_end)
            nodes[stack[-1]][name] = blob[pos:pos + length]
            pos = (pos + length + 3) & ~3
        elif token == FDT_NOP:
            continue
        elif token == FDT_END:
            break
        else:
            sys.exit(f'build-m11q-dtb: {path} has unknown FDT token {token}')
    return nodes


def check_fdt(path):
    nodes = parse_fdt(path)
    root = nodes.get('/')
    if root is None:
        sys.exit(f'build-m11q-dtb: {path} has no root node')
    for prop, expected in EXPECTED_ROOT.items():
        if root.get(prop) != expected:
            sys.exit(f'build-m11q-dtb: {path} root {prop} is not {expected.hex()}')

    memory = []
    for node_path, props in nodes.items():
        if node_path.count('/') == 1 and props.get('device_type', b'').rstrip(b'\0') == b'memory':
            memory.append((node_path, props.get('reg')))
    expected_memory = struct.pack('>IIII', 0x0, 0x10000000, 0x0, 0xF0000000)
    if memory != [('/memory@10000000', expected_memory)]:
        sys.exit(f'build-m11q-dtb: {path} memory nodes are {memory}')

    chosen = nodes.get('/chosen', {})
    if (chosen.get('linux,initrd-start') != struct.pack('>I', 0x80800000)
            or chosen.get('linux,initrd-end') != struct.pack('>I', 0x84400000)):
        sys.exit(f'build-m11q-dtb: {path} has wrong /chosen initrd range')

    guard = nodes.get('/reserved-memory/xpu_guard@84a00000')
    if (guard is None
            or guard.get('reg') != struct.pack('>IIII', 0x0, 0x84A00000, 0x0, 0x0A500000)
            or 'no-map' not in guard):
        sys.exit(f'build-m11q-dtb: {path} is missing the XPU hole guard')


def main():
    device = Path(os.environ.get('UNIXNU_DEVICE') or Path(__file__).resolve().parent.parent)
    dtc = shutil.which('dtc')
    if not dtc:
        sys.exit('build-m11q-dtb: dtc not found on PATH')

    source = device / 'dts/m11q-boot.dts'
    output = Path.cwd() / 'dts/m11q-boot.dtb'
    output.parent.mkdir(parents=True, exist_ok=True)

    # The boot DTB is the full live board FDT; vendor unit-address warnings
    # from that decompiled source are expected, so keep dtc quiet but fail on
    # any real error.
    result = subprocess.run(
        [dtc, '-q', '-I', 'dts', '-O', 'dtb', '-o', str(output), str(source)],
        text=True, capture_output=True)
    if result.returncode != 0:
        sys.exit(f'build-m11q-dtb: dtc failed:\n{result.stderr}')
    if not output.is_file() or output.stat().st_size == 0:
        sys.exit(f'build-m11q-dtb: {output} was not written')
    check_fdt(output)
    print(f'build-m11q-dtb: {output} ({output.stat().st_size} bytes)')


if __name__ == '__main__':
    main()
