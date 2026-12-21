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

# Ensure caller environment cannot pollute default single-threaded test builds.
unset NPU_KIT_WORKERS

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

verify_qaic_version_value() {
    local so_path="$1"
    local sym_name="$2"
    local expected_val="$3"
    local label="$4"

    python3 - "${so_path}" "${sym_name}" "${expected_val}" "${label}" <<'PY'
import struct, sys

so_path, sym_name, expected_s, label = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
expected = int(expected_s, 0)

with open(so_path, "rb") as f:
    data = f.read()

e_shoff, = struct.unpack_from("<I", data, 32)
e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 46)

shdrs = []
for i in range(e_shnum):
    off = e_shoff + i * e_shentsize
    shdrs.append(struct.unpack_from("<10I", data, off))

def read_cstr(blob, pos):
    end = blob.find(b"\x00", pos)
    return blob[pos:end].decode("ascii", errors="replace")

dynsym_idx = None
for i, sh in enumerate(shdrs):
    if sh[1] == 11:  # SHT_DYNSYM
        dynsym_idx = i
        break
assert dynsym_idx is not None, f"FAIL [{label}]: missing SHT_DYNSYM"

ds_off = shdrs[dynsym_idx][4]
ds_size = shdrs[dynsym_idx][5]
ds_link = shdrs[dynsym_idx][6]
ds_entsize = shdrs[dynsym_idx][9]
str_off = shdrs[ds_link][4]
str_size = shdrs[ds_link][5]
dynstr = data[str_off:str_off + str_size]

found = None
for off in range(ds_off, ds_off + ds_size, ds_entsize):
    st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from("<IIIBBH", data, off)
    name = read_cstr(dynstr, st_name)
    if name == sym_name:
        found = (st_value, st_size, st_info, st_other, st_shndx)
        break

assert found is not None, f"FAIL [{label}]: symbol {sym_name} not in .dynsym"
st_value, st_size, st_info, st_other, st_shndx = found
st_bind = st_info >> 4
st_type = st_info & 0xF
st_vis = st_other & 0x3
assert st_size == 4, f"FAIL [{label}]: {sym_name} size={st_size} != 4"
assert st_bind == 1, f"FAIL [{label}]: {sym_name} bind={st_bind} != STB_GLOBAL"
assert st_type == 1, f"FAIL [{label}]: {sym_name} type={st_type} != STT_OBJECT"
assert st_vis == 0, f"FAIL [{label}]: {sym_name} vis={st_vis} != STV_DEFAULT"
assert 0 < st_shndx < len(shdrs), f"FAIL [{label}]: {sym_name} invalid shndx={st_shndx} (shnum={len(shdrs)})"

sec = shdrs[st_shndx]
sh_type, sh_addr, sh_offset, sh_size = sec[1], sec[3], sec[4], sec[5]
assert sh_type in (1, 8), f"FAIL [{label}]: {sym_name} unexpected section type={sh_type} (expected SHT_PROGBITS=1 or SHT_NOBITS=8)"
delta = st_value - sh_addr
assert 0 <= delta <= sh_size - 4, f"FAIL [{label}]: {sym_name} out of section bounds (st_value=0x{st_value:x}, sh_addr=0x{sh_addr:x}, sh_size={sh_size})"
if sh_type == 8:  # SHT_NOBITS (.bss)
    actual = 0
else:  # SHT_PROGBITS (.data / .rodata)
    assert sh_offset + delta + 4 <= len(data), f"FAIL [{label}]: {sym_name} file offset out of range"
    actual, = struct.unpack_from("<I", data, sh_offset + delta)

assert actual == expected, f"FAIL [{label}]: {sym_name} value={actual} != expected {expected}"
print(f"PASS [{label}]: {sym_name} verified OBJECT GLOBAL DEFAULT size=4 value={actual} (0x{actual:x})")
PY
}

verify_workers3_symbols() {
    local so_path="$1"
    local label="$2"
    local dynsym symtab

    dynsym="$("${READELF_BIN}" --dyn-syms -W "${so_path}")"
    symtab="$("${READELF_BIN}" -s -W "${so_path}")"

    local expected_qurt=(
        qurt_thread_get_id
        qurt_thread_get_priority
        qurt_thread_create
        qurt_thread_join
        qurt_futex_wait
        qurt_futex_wake
        qurt_hvx_unlock
    )
    for sym in "${expected_qurt[@]}"; do
        if ! grep -Eq "GLOBAL[[:space:]]+DEFAULT[[:space:]]+UND[[:space:]]+${sym}$" <<< "${dynsym}"; then
            echo "FAIL [${label}]: missing GLOBAL DEFAULT UND ${sym} in .dynsym" >&2
            echo "${dynsym}" >&2
            exit 1
        fi
    done

    local allowed_re='^(qurt_thread_get_id|qurt_thread_get_priority|qurt_thread_create|qurt_thread_join|qurt_futex_wait|qurt_futex_wake|qurt_hvx_unlock)$'
    local bad_qurt
    bad_qurt="$(awk -v re="${allowed_re}" '$1 ~ /^[0-9]+:$/ && $8 ~ /^qurt_/ && $8 !~ re { print $8 }' <<< "${dynsym}")"
    if [[ -n "${bad_qurt}" ]]; then
        echo "FAIL [${label}]: unexpected qurt_* symbol(s) in .dynsym: ${bad_qurt}" >&2
        exit 1
    fi

    if grep -Eq "UND[[:space:]]+memcpy$" <<< "${dynsym}"; then
        echo "FAIL [${label}]: unexpected memcpy import in .dynsym" >&2
        exit 1
    fi

    if ! awk '$1 ~ /^[0-9]+:$/ && ($3 == "49152" || tolower($3) == "0xc000") && $4 == "OBJECT" && $7 != "UND" && $8 == "g_worker_stacks" { found = 1 } END { exit(found ? 0 : 1) }' <<< "${symtab}"; then
        echo "FAIL [${label}]: expected g_worker_stacks (49152 bytes) in .symtab/.bss" >&2
        exit 1
    fi

    echo "PASS [${label}]: exact 7 qurt_* imports, 0 qurt_thread_attr_*, 0 memcpy, g_worker_stacks (49152 B) present"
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

echo ""
echo "=== 1e. Building & verifying libnpu_smoke_skel.so with --export-qaic-version (default=0) ==="
SMOKE_QVER0_DIR="${TMPDIR_LINK}/smoke_qver0"
mkdir -p "${SMOKE_QVER0_DIR}"
SMOKE_QVER0_SO="${SMOKE_QVER0_DIR}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_QVER0_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --export-qaic-version \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_QVER0_SO}" "libnpu_smoke_skel.so (--export-qaic-version)"
verify_qaic_version_value "${SMOKE_QVER0_SO}" "npu_smoke_skel_invoke_qaic_version" 0 "smoke --export-qaic-version"

echo ""
echo "=== 1f. Building & verifying libnpu_smoke_skel.so with --export-qaic-version=10042 ==="
SMOKE_QVERN_DIR="${TMPDIR_LINK}/smoke_qvern"
mkdir -p "${SMOKE_QVERN_DIR}"
SMOKE_QVERN_SO="${SMOKE_QVERN_DIR}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_QVERN_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --export-qaic-version=10042 \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_QVERN_SO}" "libnpu_smoke_skel.so (--export-qaic-version=10042)"
verify_qaic_version_value "${SMOKE_QVERN_SO}" "npu_smoke_skel_invoke_qaic_version" 10042 "smoke --export-qaic-version=10042"

echo ""
echo "=== 1g. Verifying NPU_KIT_WORKERS env var, --workers=0 CLI override, and --workers=2 [NOTE] ==="
QURT_PROBE_DIR="${TMPDIR_LINK}/qurt_env_probe"
mkdir -p "${QURT_PROBE_DIR}"
cat > "${QURT_PROBE_DIR}/qurt_env_probe.c" <<'EOF'
#include "tf_qurt.h"
#include "remote.h"

__attribute__((visibility("default")))
int qurt_env_probe_skel_invoke(uint32_t sc, remote_arg *pra) {
    (void)sc;
    (void)pra;
    qurt_thread_t tid = qurt_thread_get_id();
    int rc = qurt_hvx_unlock();
    return (int)tid + rc;
}
EOF

PROBE_ENV_W3_SO="${QURT_PROBE_DIR}/libqurt_env_w3_skel.so"
NPU_KIT_WORKERS=3 "${REPO_ROOT}/build.sh" \
    --name qurt_env_probe \
    --out "${PROBE_ENV_W3_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --src "${QURT_PROBE_DIR}/qurt_env_probe.c"

PROBE_W3_DYNSYM="$("${READELF_BIN}" --dyn-syms -W "${PROBE_ENV_W3_SO}")"
for sym in qurt_thread_get_id qurt_hvx_unlock; do
    if ! grep -Eq "GLOBAL[[:space:]]+DEFAULT[[:space:]]+UND[[:space:]]+${sym}$" <<< "${PROBE_W3_DYNSYM}"; then
        echo "FAIL [NPU_KIT_WORKERS=3 env]: expected ${sym} GLOBAL DEFAULT UND in .dynsym" >&2
        echo "${PROBE_W3_DYNSYM}" >&2
        exit 1
    fi
done
echo "PASS [NPU_KIT_WORKERS=3 env]: enables 7-import QuRT runtime interface"

PROBE_OVERRIDE_W0_SO="${QURT_PROBE_DIR}/libqurt_env_w0_skel.so"
NPU_KIT_WORKERS=3 "${REPO_ROOT}/build.sh" \
    --name qurt_env_probe \
    --out "${PROBE_OVERRIDE_W0_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --workers=0 \
    --src "${QURT_PROBE_DIR}/qurt_env_probe.c"

if "${READELF_BIN}" --dyn-syms -W "${PROBE_OVERRIDE_W0_SO}" | grep -Eq "UND[[:space:]]+qurt_"; then
    echo "FAIL [NPU_KIT_WORKERS=3 --workers=0]: unexpected qurt_* import after --workers=0 override" >&2
    exit 1
fi
echo "PASS [NPU_KIT_WORKERS=3 --workers=0]: overrides back to single-threaded (0 qurt_*)"

PROBE_W2_SO="${QURT_PROBE_DIR}/libqurt_env_w2_skel.so"
PROBE_W2_STDERR="${QURT_PROBE_DIR}/w2_stderr.txt"
"${REPO_ROOT}/build.sh" \
    --name qurt_env_probe \
    --out "${PROBE_W2_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --workers=2 \
    --src "${QURT_PROBE_DIR}/qurt_env_probe.c" \
    2> "${PROBE_W2_STDERR}"
if ! grep -Fq "[NOTE]" "${PROBE_W2_STDERR}"; then
    echo "FAIL [--workers=2]: expected non-fatal [NOTE] on stderr" >&2
    cat "${PROBE_W2_STDERR}" >&2
    exit 1
fi
echo "PASS [--workers=2]: emitted non-fatal [NOTE] and built cleanly"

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

    echo ""
    echo "=== 2c. Building & verifying libhmx_prefill_skel.so with --workers 3 ==="
    HMX_W3_DIR="${TMPDIR_LINK}/hmx_workers3"
    mkdir -p "${HMX_W3_DIR}"
    HMX_W3_SO="${HMX_W3_DIR}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_W3_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --workers 3 \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_W3_SO}" "libhmx_prefill_skel.so (--workers 3)"
    verify_workers3_symbols "${HMX_W3_SO}" "libhmx_prefill_skel.so (--workers 3)"

    echo ""
    echo "=== 2c-env. Verifying NPU_KIT_WORKERS=3 env and --workers=0 override on libhmx_prefill_skel.so ==="
    HMX_ENV_W3_DIR="${TMPDIR_LINK}/hmx_env_workers3"
    mkdir -p "${HMX_ENV_W3_DIR}"
    HMX_ENV_W3_SO="${HMX_ENV_W3_DIR}/libhmx_prefill_skel.so"
    NPU_KIT_WORKERS=3 "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_ENV_W3_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"
    verify_workers3_symbols "${HMX_ENV_W3_SO}" "libhmx_prefill_skel.so (NPU_KIT_WORKERS=3 env)"
    if ! cmp -s "${HMX_W3_SO}" "${HMX_ENV_W3_SO}"; then
        echo "FAIL [hmx_prefill NPU_KIT_WORKERS=3 env]: output differs from --workers 3" >&2
        exit 1
    fi
    echo "PASS [hmx_prefill NPU_KIT_WORKERS=3 env]: bit-identical to --workers 3"

    HMX_ENV_W0_DIR="${TMPDIR_LINK}/hmx_env_workers0"
    mkdir -p "${HMX_ENV_W0_DIR}"
    HMX_ENV_W0_SO="${HMX_ENV_W0_DIR}/libhmx_prefill_skel.so"
    NPU_KIT_WORKERS=3 "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_ENV_W0_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --workers=0 \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"
    if "${READELF_BIN}" --dyn-syms -W "${HMX_ENV_W0_SO}" | grep -Eq "UND[[:space:]]+qurt_"; then
        echo "FAIL [hmx_prefill NPU_KIT_WORKERS=3 --workers=0]: unexpected qurt_* import" >&2
        exit 1
    fi
    if ! cmp -s "${HMX_SO}" "${HMX_ENV_W0_SO}"; then
        echo "FAIL [hmx_prefill NPU_KIT_WORKERS=3 --workers=0]: output differs from default single-threaded build" >&2
        exit 1
    fi
    echo "PASS [hmx_prefill NPU_KIT_WORKERS=3 --workers=0]: bit-identical to single-threaded default (0 qurt_*)"

    echo ""
    echo "--- libhmx_prefill_skel.so (--workers 3) dynamic symbols (--dyn-syms -W) ---"
    "${READELF_BIN}" --dyn-syms -W "${HMX_W3_SO}"

    echo ""
    echo "=== 2d. Building & verifying libhmx_prefill_skel.so with --export-qaic-version (default=0) ==="
    HMX_QVER0_DIR="${TMPDIR_LINK}/hmx_qver0"
    mkdir -p "${HMX_QVER0_DIR}"
    HMX_QVER0_SO="${HMX_QVER0_DIR}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_QVER0_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --export-qaic-version \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_QVER0_SO}" "libhmx_prefill_skel.so (--export-qaic-version)"
    verify_qaic_version_value "${HMX_QVER0_SO}" "hmx_prefill_skel_invoke_qaic_version" 0 "hmx_prefill --export-qaic-version"

    echo ""
    echo "=== 2e. Building & verifying libhmx_prefill_skel.so with --export-qaic-version=10042 ==="
    HMX_QVERN_DIR="${TMPDIR_LINK}/hmx_qvern"
    mkdir -p "${HMX_QVERN_DIR}"
    HMX_QVERN_SO="${HMX_QVERN_DIR}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_QVERN_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --export-qaic-version=10042 \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_QVERN_SO}" "libhmx_prefill_skel.so (--export-qaic-version=10042)"
    verify_qaic_version_value "${HMX_QVERN_SO}" "hmx_prefill_skel_invoke_qaic_version" 10042 "hmx_prefill --export-qaic-version=10042"

    echo ""
    echo "=== 2f. Building & verifying libhmx_prefill_skel.so combined (--workers 3 --add-dt-hexagon-ver --export-qaic-version) ==="
    HMX_COMBO_DIR="${TMPDIR_LINK}/hmx_combo"
    mkdir -p "${HMX_COMBO_DIR}"
    HMX_COMBO_SO="${HMX_COMBO_DIR}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_COMBO_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --workers 3 \
        --add-dt-hexagon-ver \
        --export-qaic-version \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_COMBO_SO}" "libhmx_prefill_skel.so (combined)"
    verify_workers3_symbols "${HMX_COMBO_SO}" "libhmx_prefill_skel.so (combined)"
    verify_qaic_version_value "${HMX_COMBO_SO}" "hmx_prefill_skel_invoke_qaic_version" 0 "hmx_prefill (combined)"
    "${READELF_BIN}" -h -l -S -d -r --dyn-syms -W "${HMX_COMBO_SO}" >/dev/null
    "${READELF_BIN}" -d "${HMX_COMBO_SO}" | grep -Eq '^[[:space:]]*0x70000001[[:space:]]+\(HEXAGON_VER\)[[:space:]]+(3|0x3)[[:space:]]*$' \
        || { echo "FAIL [hmx_prefill combined]: missing DT_HEXAGON_VER=3" >&2; exit 1; }
fi

echo ""
echo "ALL HEXAGON LINK TESTS PASSED"
