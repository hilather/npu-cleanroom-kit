#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# Build and run host-side unit tests for the clean-room FastRPC dispatcher
# and clean-room HAP headers under strict warnings (-Wall -Wextra -Werror
# -Wpedantic) and ASan+UBSan at both -O0 and -O2, plus freestanding Hexagon
# v81 cross-compile & ELF symbol checks.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

CC="${CC:-clang}"
if [[ -n "${HEXAGON_CLANG:-}" ]]; then
    HEXAGON_CC="${HEXAGON_CLANG}"
elif [[ -n "${NPU_TOOLCHAIN_DIR:-}" && -x "${NPU_TOOLCHAIN_DIR}/bin/clang" ]]; then
    HEXAGON_CC="${NPU_TOOLCHAIN_DIR}/bin/clang"
elif [[ -x "${HOME}/opt/hexagon-llvm/bin/clang" ]]; then
    HEXAGON_CC="${HOME}/opt/hexagon-llvm/bin/clang"
else
    HEXAGON_CC="${CC}"
fi

if [[ -z "${LLVM_READELF:-}" ]]; then
    HEXAGON_CC_DIR="$(dirname "${HEXAGON_CC}")"
    if [[ "${HEXAGON_CC}" == */* && -x "${HEXAGON_CC_DIR}/llvm-readelf" ]]; then
        LLVM_READELF="${HEXAGON_CC_DIR}/llvm-readelf"
    else
        LLVM_READELF="llvm-readelf"
    fi
fi

TMPDIR_TESTS="$(mktemp -d)"
trap 'rm -rf "${TMPDIR_TESTS}"' EXIT

COMMON_CFLAGS=(
    -std=c11
    -Wall
    -Wextra
    -Werror
    -Wpedantic
    -g
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
    -I"${REPO_ROOT}/include"
    -I"${REPO_ROOT}/include/compat"
    -I"${REPO_ROOT}/include/fastrpc"
    -I"${REPO_ROOT}/dispatcher"
)

DISPATCHER_SRCS=(
    "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c"
    "${REPO_ROOT}/tests/test_dispatcher.c"
)

SMOKE_SKEL_SRCS=(
    "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c"
    "${REPO_ROOT}/tests/test_smoke_skel.c"
)

HAP_TEST_SRC="${REPO_ROOT}/tests/test_hap_abi.c"
QURT_TEST_SRC="${REPO_ROOT}/tests/test_qurt_fallback.c"

for OPT in -O0 -O2; do
    echo "=== test_dispatcher (${OPT}, ASan+UBSan) ==="
    "${CC}" "${OPT}" "${COMMON_CFLAGS[@]}" "${DISPATCHER_SRCS[@]}" \
        -o "${TMPDIR_TESTS}/test_dispatcher_${OPT#-}"
    "${TMPDIR_TESTS}/test_dispatcher_${OPT#-}"

    echo ""
    echo "=== test_smoke_skel (${OPT}, ASan+UBSan) ==="
    "${CC}" "${OPT}" "${COMMON_CFLAGS[@]}" -I"${REPO_ROOT}/tests/smoke_skel" \
        "${SMOKE_SKEL_SRCS[@]}" -o "${TMPDIR_TESTS}/test_smoke_skel_${OPT#-}"
    "${TMPDIR_TESTS}/test_smoke_skel_${OPT#-}"

    echo ""
    echo "=== test_hap_abi weak-missing (${OPT}, -fshort-enums, ASan+UBSan) ==="
    "${CC}" "${OPT}" "${COMMON_CFLAGS[@]}" \
        -fshort-enums -DTF_HAP_SHORT_ENUMS_TEST -DTF_HAP_TEST_WITH_MOCKS=0 \
        "${HAP_TEST_SRC}" -o "${TMPDIR_TESTS}/test_hap_abi_nomocks_${OPT#-}"
    "${TMPDIR_TESTS}/test_hap_abi_nomocks_${OPT#-}"

    echo ""
    echo "=== test_hap_abi weak-present mocks (${OPT}, -fshort-enums, ASan+UBSan) ==="
    "${CC}" "${OPT}" "${COMMON_CFLAGS[@]}" \
        -fshort-enums -DTF_HAP_SHORT_ENUMS_TEST -DTF_HAP_TEST_WITH_MOCKS=1 \
        "${HAP_TEST_SRC}" -o "${TMPDIR_TESTS}/test_hap_abi_mocks_${OPT#-}"
    "${TMPDIR_TESTS}/test_hap_abi_mocks_${OPT#-}"

    echo ""
    echo "=== test_qurt_fallback (${OPT}, ASan+UBSan) ==="
    "${CC}" "${OPT}" "${COMMON_CFLAGS[@]}" \
        "${QURT_TEST_SRC}" -o "${TMPDIR_TESTS}/test_qurt_fallback_${OPT#-}"
    "${TMPDIR_TESTS}/test_qurt_fallback_${OPT#-}"
    echo ""
done

echo "=== test_dt_hexagon_ver.py (Python unittest) ==="
python3 "${REPO_ROOT}/tests/test_dt_hexagon_ver.py"
echo ""

if "${HEXAGON_CC}" --print-targets 2>/dev/null | grep -qi hexagon; then
    CLANG_RES_DIR="$("${HEXAGON_CC}" -print-resource-dir)"
    HEXAGON_CFLAGS=(
        --target=hexagon-unknown-elf
        -mcpu=hexagonv81
        -fPIC
        -O2
        -std=c11
        -ffreestanding
        -fno-stack-protector
        -fvisibility=hidden
        -nostdinc
        -Wall
        -Wextra
        -Werror
        -Wpedantic
        -isystem "${CLANG_RES_DIR}/include"
        -I"${REPO_ROOT}/include/freestanding"
        -I"${REPO_ROOT}/include"
        -I"${REPO_ROOT}/include/compat"
        -I"${REPO_ROOT}/include/fastrpc"
        -I"${REPO_ROOT}/dispatcher"
    )

    echo "=== Freestanding Hexagon v81 compile check: hmx_prefill_skel.c ==="
    "${HEXAGON_CC}" "${HEXAGON_CFLAGS[@]}" \
        -c "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -o "${TMPDIR_TESTS}/hmx_prefill_skel_hex.o"
    echo "PASS freestanding Hexagon v81 compile check (${TMPDIR_TESTS}/hmx_prefill_skel_hex.o)"

    echo ""
    echo "=== Freestanding Hexagon v81 compile check: smoke_skel.c ==="
    "${HEXAGON_CC}" "${HEXAGON_CFLAGS[@]}" -I"${REPO_ROOT}/tests/smoke_skel" \
        -c "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
        -o "${TMPDIR_TESTS}/smoke_skel_hex.o"
    echo "PASS freestanding Hexagon v81 compile check (${TMPDIR_TESTS}/smoke_skel_hex.o)"

    echo ""
    echo "=== Freestanding Hexagon v81 compile check: test_hap_abi.c ==="
    HAP_HEX_OBJ="${TMPDIR_TESTS}/test_hap_abi_hex.o"
    "${HEXAGON_CC}" "${HEXAGON_CFLAGS[@]}" \
        -c "${HAP_TEST_SRC}" \
        -o "${HAP_HEX_OBJ}"
    echo "PASS freestanding Hexagon v81 compile check (${HAP_HEX_OBJ})"

    echo ""
    echo "=== Freestanding Hexagon v81 compile check: test_qurt_fallback.c ==="
    QURT_HEX_OBJ="${TMPDIR_TESTS}/test_qurt_fallback_hex.o"
    "${HEXAGON_CC}" "${HEXAGON_CFLAGS[@]}" \
        -c "${QURT_TEST_SRC}" \
        -o "${QURT_HEX_OBJ}"
    echo "PASS freestanding Hexagon v81 compile check (${QURT_HEX_OBJ})"

    echo ""
    echo "=== Negative check: Hexagon -fno-short-enums must fail _Static_assert ==="
    if "${HEXAGON_CC}" "${HEXAGON_CFLAGS[@]}" -fno-short-enums \
        -c "${HAP_TEST_SRC}" -o "${TMPDIR_TESTS}/test_hap_abi_bad.o" 2>/dev/null; then
        echo "FAIL: expected -fno-short-enums compile to fail _Static_assert" >&2
        exit 1
    fi
    echo "PASS negative check (-fno-short-enums rejected at compile time)"

    if command -v "${LLVM_READELF}" >/dev/null 2>&1; then
        echo ""
        echo "=== Verify Hexagon ELF symbol bindings (llvm-readelf -s -W) ==="
        SYMTAB="$("${LLVM_READELF}" -s -W "${HAP_HEX_OBJ}")"

        if ! echo "${SYMTAB}" | grep -Eq "GLOBAL[[:space:]]+DEFAULT[[:space:]]+UND[[:space:]]+HAP_power_set$"; then
            echo "FAIL: HAP_power_set is not GLOBAL DEFAULT UND in ${HAP_HEX_OBJ}" >&2
            echo "${SYMTAB}" >&2
            exit 1
        fi

        WEAK_SYMS=(
            crm_query_capability
            compute_resource_attr_init_v2
            compute_resource_attr_init
            compute_resource_attr_set_vtcm_param
            compute_resource_attr_set_hmx_param
            compute_resource_acquire
            compute_resource_attr_get_vtcm_ptr
            compute_resource_release
            crm_hmx_lock4
            crm_hmx_unlock4
            crm_hmx_lock3
            crm_hmx_unlock3
            compute_resource_hmx_lock
            compute_resource_hmx_unlock
        )

        for SYM in "${WEAK_SYMS[@]}"; do
            if ! echo "${SYMTAB}" | grep -Eq "WEAK[[:space:]]+DEFAULT[[:space:]]+UND[[:space:]]+${SYM}$"; then
                echo "FAIL: ${SYM} is not WEAK DEFAULT UND in ${HAP_HEX_OBJ}" >&2
                echo "${SYMTAB}" >&2
                exit 1
            fi
        done
        echo "PASS Hexagon ELF symbol check (HAP_power_set GLOBAL UND + all 14 compute_res WEAK UND)"

        if "${LLVM_READELF}" -s -W "${QURT_HEX_OBJ}" | grep -Eq "UND[[:space:]]+qurt_"; then
            echo "FAIL: unexpected qurt_* symbol reference in ${QURT_HEX_OBJ}" >&2
            "${LLVM_READELF}" -s -W "${QURT_HEX_OBJ}" >&2
            exit 1
        fi
        echo "PASS Hexagon QuRT fallback check (zero qurt_* external symbol references)"

        for DISP_OBJ in "${TMPDIR_TESTS}/hmx_prefill_skel_hex.o" "${TMPDIR_TESTS}/smoke_skel_hex.o"; do
            if "${LLVM_READELF}" -s -W "${DISP_OBJ}" | grep -Eq "UND[[:space:]]+memcpy$"; then
                echo "FAIL: unexpected memcpy reference in freestanding dispatcher ${DISP_OBJ}" >&2
                "${LLVM_READELF}" -s -W "${DISP_OBJ}" >&2
                exit 1
            fi
        done
        echo "PASS Hexagon freestanding dispatcher check (zero memcpy references)"
    else
        echo "WARN: ${LLVM_READELF} not found; skipping Hexagon ELF symbol table check"
    fi
fi
