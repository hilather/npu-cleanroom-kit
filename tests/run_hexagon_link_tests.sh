#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# End-to-end Hexagon v81 + HVX + HMX link, ELF invariant, and disassembly
# packet-pairing verification tests using build.sh and the pinned upstream
# LLVM toolchain (no Hexagon SDK, no qaic, no -lm).
#
# Usage:
#   NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm ./tests/run_hexagon_link_tests.sh
#   TRITSPEED_DIR=/path/to/tritspeed-android ./tests/run_hexagon_link_tests.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

TOOLCHAIN_DIR="${NPU_TOOLCHAIN_DIR:-${HOME}/opt/hexagon-llvm}"
READELF_BIN="${TOOLCHAIN_DIR}/bin/llvm-readelf"
OBJDUMP_BIN="${TOOLCHAIN_DIR}/bin/llvm-objdump"
ARCH="${HEXAGON_ARCH:-v81}"

if [[ $# -ge 1 && -z "${TRITSPEED_DIR:-}" ]]; then
    TRITSPEED_DIR="$1"
fi

TMPDIR_LINK="$(mktemp -d)"
trap 'rm -rf "${TMPDIR_LINK}"' EXIT

verify_hmx_packets() {
    local so_path="$1"
    local label="$2"
    local disasm
    disasm="$("${OBJDUMP_BIN}" -d "--mcpu=hexagon${ARCH}" "--mattr=+hmx,+hvx${ARCH},+hvx-length128b" "${so_path}")"

    local ok=1
    if ! grep -Eq 'bias = mxmem2\(' <<< "${disasm}"; then
        echo "FAIL [${label}]: missing 'bias = mxmem2(...)' in disassembly" >&2
        ok=0
    fi
    if ! grep -Eq 'mxclracc\.hf' <<< "${disasm}"; then
        echo "FAIL [${label}]: missing 'mxclracc.hf' in disassembly" >&2
        ok=0
    fi
    if ! grep -Eq 'mxmem\([^)]*\):after\.hf = acc' <<< "${disasm}"; then
        echo "FAIL [${label}]: missing 'mxmem(...):after.hf = acc' in disassembly" >&2
        ok=0
    fi

    # Confirm activation.hf = mxmem(...):deep and weight.hf = mxmem(...) are paired
    # inside a single VLIW packet ({ ... }).
    local paired_count
    paired_count="$(awk '
        BEGIN { in_pkt = 0; has_act = 0; has_wgt = 0; pairs = 0 }
        /\{/ { in_pkt = 1; has_act = 0; has_wgt = 0 }
        in_pkt && /activation\.hf[[:space:]]*=[[:space:]]*mxmem\([^)]*\):deep/ { has_act = 1 }
        in_pkt && /weight\.hf[[:space:]]*=[[:space:]]*mxmem\([^)]*\)/ { has_wgt = 1 }
        /\}/ {
            if (in_pkt && has_act && has_wgt) pairs++
            in_pkt = 0; has_act = 0; has_wgt = 0
        }
        END { print pairs }
    ' <<< "${disasm}")"

    if [[ "${paired_count}" -lt 1 ]]; then
        echo "FAIL [${label}]: activation.hf = mxmem(...):deep and weight.hf = mxmem(...) not paired in a single VLIW packet" >&2
        ok=0
    fi

    if [[ ${ok} -ne 1 ]]; then
        exit 1
    fi
    echo "PASS [${label}]: HMX disassembly verified (bias=mxmem2, mxclracc.hf, ${paired_count} paired act:deep+weight packet(s), mxmem:after.hf=acc)"
}

echo "=== 1. Building & verifying tests/smoke_skel -> libnpu_smoke_skel.so (default, no DT_HEXAGON_VER) ==="
SMOKE_SO="${TMPDIR_LINK}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_SO}" "libnpu_smoke_skel.so"
if "${READELF_BIN}" -d "${SMOKE_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]|\(HEXAGON_VER\)'; then
    echo "FAIL [libnpu_smoke_skel.so]: unexpected DT_HEXAGON_VER present in default build" >&2
    exit 1
fi

echo ""
echo "=== 1a. Determinism check: rebuilding default libnpu_smoke_skel.so ==="
SMOKE_DET_DIR="${TMPDIR_LINK}/smoke_determinism"
mkdir -p "${SMOKE_DET_DIR}"
SMOKE_SO_2="${SMOKE_DET_DIR}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_SO_2}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

if ! cmp -s "${SMOKE_SO}" "${SMOKE_SO_2}"; then
    echo "FAIL [libnpu_smoke_skel.so]: default build is not bit-deterministic across identical runs" >&2
    exit 1
fi
echo "PASS [libnpu_smoke_skel.so]: default build is bit-for-bit deterministic ($(sha256sum "${SMOKE_SO}" | awk '{print $1}'))"

echo ""
echo "--- libnpu_smoke_skel.so dynamic section (-d) ---"
"${READELF_BIN}" -d "${SMOKE_SO}"
echo ""
echo "--- libnpu_smoke_skel.so dynamic symbols (--dyn-syms -W) ---"
"${READELF_BIN}" --dyn-syms -W "${SMOKE_SO}"

echo ""
echo "=== 1b. Building & verifying libnpu_smoke_skel.so with --add-dt-hexagon-ver (default=3) ==="
SMOKE_HEXVER3_DIR="${TMPDIR_LINK}/smoke_hexver3"
mkdir -p "${SMOKE_HEXVER3_DIR}"
SMOKE_HEXVER3_SO="${SMOKE_HEXVER3_DIR}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_HEXVER3_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --add-dt-hexagon-ver \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_HEXVER3_SO}" "libnpu_smoke_skel.so (--add-dt-hexagon-ver)"
"${READELF_BIN}" -h -l -S -d -r --dyn-syms -W "${SMOKE_HEXVER3_SO}" >/dev/null
"${READELF_BIN}" -d "${SMOKE_HEXVER3_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]+\(HEXAGON_VER\)[[:space:]]+(3|0x3)[[:space:]]*$' \
    || { echo "FAIL [smoke --add-dt-hexagon-ver]: missing DT_HEXAGON_VER=3" >&2; exit 1; }

echo ""
echo "=== 1c. Building & verifying libnpu_smoke_skel.so with --add-dt-hexagon-ver=4 ==="
SMOKE_HEXVER4_DIR="${TMPDIR_LINK}/smoke_hexver4"
mkdir -p "${SMOKE_HEXVER4_DIR}"
SMOKE_HEXVER4_SO="${SMOKE_HEXVER4_DIR}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_HEXVER4_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --add-dt-hexagon-ver=4 \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_HEXVER4_SO}" "libnpu_smoke_skel.so (--add-dt-hexagon-ver=4)"
"${READELF_BIN}" -h -l -S -d -r --dyn-syms -W "${SMOKE_HEXVER4_SO}" >/dev/null
"${READELF_BIN}" -d "${SMOKE_HEXVER4_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]+\(HEXAGON_VER\)[[:space:]]+(4|0x4)[[:space:]]*$' \
    || { echo "FAIL [smoke --add-dt-hexagon-ver=4]: missing DT_HEXAGON_VER=4" >&2; exit 1; }

echo ""
echo "=== 1d. Building & verifying libnpu_smoke_skel.so with --add-dt-hexagon-ver=0x10 ==="
SMOKE_HEXVER16_DIR="${TMPDIR_LINK}/smoke_hexver16"
mkdir -p "${SMOKE_HEXVER16_DIR}"
SMOKE_HEXVER16_SO="${SMOKE_HEXVER16_DIR}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_HEXVER16_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --add-dt-hexagon-ver=0x10 \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_HEXVER16_SO}" "libnpu_smoke_skel.so (--add-dt-hexagon-ver=0x10)"
"${READELF_BIN}" -h -l -S -d -r --dyn-syms -W "${SMOKE_HEXVER16_SO}" >/dev/null
"${READELF_BIN}" -d "${SMOKE_HEXVER16_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]+\(HEXAGON_VER\)[[:space:]]+(16|0x10)[[:space:]]*$' \
    || { echo "FAIL [smoke --add-dt-hexagon-ver=0x10]: missing DT_HEXAGON_VER=0x10 (16)" >&2; exit 1; }

echo ""
echo "--- libnpu_smoke_skel.so (--add-dt-hexagon-ver) program/section/dynamic headers ---"
"${READELF_BIN}" -l -S -d -W "${SMOKE_HEXVER3_SO}"

if [[ -n "${TRITSPEED_DIR:-}" ]]; then
    echo ""
    echo "=== 2. Building & verifying tritspeed hmx_prefill -> libhmx_prefill_skel.so (default) ==="
    HMX_SRC_DIR="${TMPDIR_LINK}/hmx_src"
    mkdir -p "${HMX_SRC_DIR}"
    TRITSPEED_SHA=""

    if git -C "${TRITSPEED_DIR}" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        REF="${TRITSPEED_REF:-}"
        if [[ -z "${REF}" ]]; then
            if git -C "${TRITSPEED_DIR}" rev-parse --verify origin/neon/npu-reserve-release >/dev/null 2>&1; then
                REF="origin/neon/npu-reserve-release"
            else
                REF="HEAD"
            fi
        fi
        TRITSPEED_SHA="$(git -C "${TRITSPEED_DIR}" rev-parse "${REF}")"
        echo "Extracting tracked HMX sources from ${TRITSPEED_DIR} (${REF} -> ${TRITSPEED_SHA})"
        git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_prefill_dsp.c" > "${HMX_SRC_DIR}/hmx_prefill_dsp.c"
        git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_mit_kernels.h" > "${HMX_SRC_DIR}/hmx_mit_kernels.h"
    else
        echo "Using HMX sources from ${TRITSPEED_DIR}/engine/vulkan_m1/hmx"
        cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_prefill_dsp.c" "${HMX_SRC_DIR}/hmx_prefill_dsp.c"
        cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_mit_kernels.h" "${HMX_SRC_DIR}/hmx_mit_kernels.h"
    fi

    HMX_SO="${TMPDIR_LINK}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_SO}" "libhmx_prefill_skel.so"
    if "${READELF_BIN}" -d "${HMX_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]|\(HEXAGON_VER\)'; then
        echo "FAIL [libhmx_prefill_skel.so]: unexpected DT_HEXAGON_VER present in default build" >&2
        exit 1
    fi

    HMX_SHA256="$(sha256sum "${HMX_SO}" | awk '{print $1}')"
    echo "libhmx_prefill_skel.so (default) SHA-256: ${HMX_SHA256}"
    if [[ -n "${EXPECTED_HMX_SHA256:-}" ]]; then
        if [[ "${HMX_SHA256}" != "${EXPECTED_HMX_SHA256}" ]]; then
            echo "FAIL [libhmx_prefill_skel.so]: default build SHA-256 drifted!" >&2
            echo "  expected: ${EXPECTED_HMX_SHA256}" >&2
            echo "  actual:   ${HMX_SHA256}" >&2
            exit 1
        fi
        echo "PASS [libhmx_prefill_skel.so]: default build bit-identical to EXPECTED_HMX_SHA256 (${HMX_SHA256})"
    fi

    echo ""
    echo "--- libhmx_prefill_skel.so (default) dynamic section (-d) ---"
    "${READELF_BIN}" -d "${HMX_SO}"
    echo ""
    echo "--- libhmx_prefill_skel.so (default) dynamic symbols (--dyn-syms -W) ---"
    "${READELF_BIN}" --dyn-syms -W "${HMX_SO}"

    echo ""
    echo "=== 2b. Building & verifying libhmx_prefill_skel.so with --add-dt-hexagon-ver ==="
    HMX_HEXVER_DIR="${TMPDIR_LINK}/hmx_hexver3"
    mkdir -p "${HMX_HEXVER_DIR}"
    HMX_HEXVER_SO="${HMX_HEXVER_DIR}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_HEXVER_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --add-dt-hexagon-ver \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_HEXVER_SO}" "libhmx_prefill_skel.so (--add-dt-hexagon-ver)"
    "${READELF_BIN}" -h -l -S -d -r --dyn-syms -W "${HMX_HEXVER_SO}" >/dev/null
    "${READELF_BIN}" -d "${HMX_HEXVER_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]+\(HEXAGON_VER\)[[:space:]]+(3|0x3)[[:space:]]*$' \
        || { echo "FAIL [hmx_prefill --add-dt-hexagon-ver]: missing DT_HEXAGON_VER=3" >&2; exit 1; }

    echo ""
    echo "--- libhmx_prefill_skel.so (--add-dt-hexagon-ver) program/section/dynamic headers ---"
    "${READELF_BIN}" -l -S -d -W "${HMX_HEXVER_SO}"
fi

echo ""
echo "ALL HEXAGON LINK TESTS PASSED"
