#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
pinned="$(git ls-tree HEAD -- rusefi | awk '$1 == "160000" {print $3}')"
[[ "$pinned" =~ ^[0-9a-f]{40}$ ]] || { echo "Missing pinned rusEFI source gitlink" >&2; exit 1; }

# Only the upstream project and firmware/code-generation dependencies are needed.
git submodule update --init --depth 1 rusefi
[[ "$(git -C rusefi rev-parse HEAD)" == "$pinned" ]] || { echo "Unexpected rusEFI revision" >&2; exit 1; }
git -C rusefi diff --quiet && git -C rusefi diff --cached --quiet || {
    echo "Upstream sources have local changes: commit a new source revision before publishing." >&2; exit 1;
}
git -C rusefi submodule update --init --depth 1 -- \
    firmware/ChibiOS firmware/ChibiOS-Contrib firmware/libfirmware \
    firmware/ext/lua firmware/ext/magic_enum firmware/ext/rusefi-gha \
    firmware/ext/uzlib firmware/ext/openblt firmware/controllers/lua/luaaa \
    firmware/controllers/can/wideband_firmware java_console/luaformatter \
    java_console/peak-can-basic unit_tests/googletest

for tool in arm-none-eabi-gcc arm-none-eabi-objdump java make python3 mcopy mkfs.fat fatlabel zip 7z xxd; do
    command -v "$tool" >/dev/null || { echo "Required tool missing: $tool" >&2; exit 1; }
done
# Apply our published branding-only patch to the pinned source before code generation.
git -C rusefi apply --check "$root/patches/0001-tunuino-branding.patch"
git -C rusefi apply "$root/patches/0001-tunuino-branding.patch"
export signature_white_label=Tunuino
export WHITE_LABEL=Tunuino
export AUTOMATION_REF=master
export GITHUB_SHA="$pinned"
# Fresh make output; do not use prebuilt firmware/INI from an archive.
(
    cd rusefi/firmware
    # Upstream meta reader uses optionally undefined variables.
    set +u
    source config/boards/common_script_read_meta_env.inc config/boards/proteus/meta-info-proteus_f4.env
    [[ "$SHORT_BOARD_NAME" == proteus_f4 && "$PROJECT_CPU" == ARCH_STM32F4 ]]
    make clean
    make -j"${BUILD_JOBS:-$(nproc)}" -r deliver/rusefi.bin
)
python3 scripts/verify-pair.py \
    --bin rusefi/firmware/deliver/rusefi.bin \
    --ini rusefi/firmware/tunerstudio/generated/rusefi_proteus_f4.ini \
    --header rusefi/firmware/controllers/generated/signature_proteus_f4.h \
    --source-commit "$pinned" --pipeline-commit "$(git rev-parse HEAD)" \
    --version "$(cat VERSION)" --out out
cp LICENSE out/LICENSE
