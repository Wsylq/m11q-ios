#!/usr/bin/env bash
# Host-side checks for the m11q device repository.
#
# usage: scripts/check-m11q.sh [path of the UniXNU checkout]
#
# Defaults to ../UniXNU next to this repository. Set CHECK_FETCH=1 to include
# "unixnu fetch" (network access, rewrites unixnu.lock); the default run is
# offline and only reads the committed pins. Set UNIXNU_UNIQUE_CHIP_ID to use a
# real platform seed instead of the documented 0000000000000152 sample.
set -euo pipefail

DEVICE=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
UNIXNU=${1:-$DEVICE/../UniXNU}
UNIXNU=$(cd "$UNIXNU" && pwd)
OUT=${CHECK_OUT:-${TMPDIR:-/tmp}/m11q-check}
SEED=${UNIXNU_UNIQUE_CHIP_ID:-0000000000000152}
PROFILE="ios-16.7.16-20H392"
CONFIG="$PROFILE/m11q"

# The iOS 16 profile is vendored in this repository; a fresh UniXNU checkout has
# no ios-16.7.16-20H392 directory, so install it before defconfig, ADT and status
# resolve [board] os_profile.
mkdir -p "$UNIXNU/profiles/os/$PROFILE"
cp -a "$DEVICE/profiles/os/$PROFILE/." "$UNIXNU/profiles/os/$PROFILE/"

mkdir -p "$OUT"

pass() { printf 'ok   %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1" >&2; exit 1; }
have() { command -v "$1" >/dev/null || fail "missing tool: $1"; }

have dtc
have python3

printf '== m11q host checks ==\n'
printf 'device %s\nunixnu %s\n' "$DEVICE" "$UNIXNU"

# 1. Board device tree compiles without warnings.
dtc -I dts -O dtb -i "$DEVICE/soc/msm8953/dts" \
    -o "$OUT/m11q.dtb" "$DEVICE/dts/m11q.dts" 2>"$OUT/dtc.log" \
    || fail "dtc: $(cat "$OUT/dtc.log")"
if [ -s "$OUT/dtc.log" ]; then
    fail "dtc warnings: $(cat "$OUT/dtc.log")"
fi
pass "dtc ($(stat -c %s "$OUT/m11q.dtb") bytes)"

# 1b. The boot-image DTB is the full board FDT with MP1 IDs, initrd and XPU guard.
mkdir -p "$OUT/bootdtb"
(cd "$OUT/bootdtb" && UNIXNU_DEVICE="$DEVICE" python3 "$DEVICE/scripts/build-m11q-dtb.py" >/dev/null) \
    || fail "build-m11q-dtb.py"
pass "boot dtb ($(stat -c %s "$OUT/bootdtb/dts/m11q-boot.dtb") bytes)"

# 2. ADT generation with the board memory and CPU set.
python3 "$UNIXNU/scripts/make-adt.py" --dtb "$OUT/m11q.dtb" \
    --os-profile "$UNIXNU/profiles/os/$PROFILE/profile.toml" \
    --board "$DEVICE/board.toml" \
    --unique-chip-id "$SEED" --data-ramdisk --trust-cache \
    --output "$OUT/m11q.adt" >/dev/null \
    || fail "make-adt.py"
pass "make-adt.py ($(stat -c %s "$OUT/m11q.adt") bytes)"

# 3. The resolved configuration keeps the ARMv8.0 and eMMC board overrides.
"$UNIXNU/unixnu" defconfig m11q_defconfig -D "$DEVICE" >/dev/null 2>&1 \
    || fail "unixnu defconfig"
config="$UNIXNU/out/m11q/$CONFIG/.config"
grep -qx 'CONFIG_XNU_NATIVE_PAN=n' "$config" || fail "PAN override missing"
grep -qx 'CONFIG_XNU_NATIVE_UFS=n' "$config" || fail "eMMC override missing"
pass "unixnu defconfig"

# 4. Optional source fetch, then the source and patch resolution.
if [ "${CHECK_FETCH:-0}" = 1 ]; then
    "$UNIXNU/unixnu" fetch -D "$DEVICE" >/dev/null 2>&1 || fail "unixnu fetch"
    pass "unixnu fetch"
fi
"$UNIXNU/unixnu" status --json -D "$DEVICE" >"$OUT/status.json" 2>"$OUT/status.err" \
    || fail "unixnu status: $(cat "$OUT/status.err")"
python3 - "$OUT/status.json" <<'PY'
import json
import sys

status = json.load(open(sys.argv[1]))
assert status["configured"], "device is not configured"
assert status["name"] == "m11q", status["name"]
wanted = {"ArmDTPlatform", "ArmCpu", "SoftwareAES", "XnuPrelink", "DarwinBoot"}
have = {component["id"] for component in status["components"]}
missing = wanted - have
assert not missing, f"components missing: {sorted(missing)}"
assert status["patch_order"], "no architecture patches resolved"
print(f'ok   unixnu status ({len(have)} components, {len(status["patch_order"])} patches)')
PY

# 5. The assembled tree contains the board package and the source lock.
"$UNIXNU/unixnu" tree -D "$DEVICE" >/dev/null 2>&1 || fail "unixnu tree"
[ -d "$UNIXNU/out/m11q/$CONFIG/tree/kits/m11q" ] \
    || fail "tree/kits/m11q missing"
[ -s "$DEVICE/unixnu.lock" ] || fail "unixnu.lock missing"
pass "unixnu tree"

# 6. ArmCpu is the build input resolved from this repository's drivers/ArmCpu.
[ -s "$DEVICE/drivers/ArmCpu/ArmCpu.cpp" ] || fail "drivers/ArmCpu/ArmCpu.cpp missing"
# Reject the retired project name and its spacing/punctuation variants. The
# bracket keeps this pattern from matching its own text.
if grep -rqiE "h[a]k[ _.-]?ios|h[a]ck[ _.-]?ios|h[a]ki[ _.-]?os|wh[y]red|sdm6[6]0" "$DEVICE" --exclude-dir=.git --exclude-dir=.cache; then
    fail "retired board/product name found in the repository"
fi
pass "ArmCpu source and board naming"

# 7. Record checker.
python3 "$UNIXNU/scripts/porting-record.py" check --device "$DEVICE" \
    || fail "porting-record.py check"

printf '== all m11q host checks passed ==\n'
