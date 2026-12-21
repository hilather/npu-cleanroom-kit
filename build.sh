#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# Build a Hexagon DSP FastRPC skeleton shared library (.so) using ONLY the
# clean-room upstream LLVM/Clang/LLD + compiler-rt toolchain (no Hexagon SDK,
# no qaic, no -lm).
#
# Usage:
#   build.sh --name <iface_name> --out <output.so> --src <file.c> [--src <file2.c> ...] \
#            [-I <incdir> ...] [-D <macro> ...] [--compat-headers] [--toolchain <dir>] \
#            [--arch v81] [--workers <N>] [--add-dt-hexagon-ver[=<val>]] \
#            [--export-qaic-version[=<val>]] [--no-verify]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

usage() {
    cat <<'EOF'
Usage:
  build.sh --name <iface_name> --out <output.so> --src <file.c> [--src <file2.c> ...] \
           [-I <incdir> ...] [-D <macro> ...] [--compat-headers] [--toolchain <dir>] \
           [--arch v81] [--workers <N>] [--add-dt-hexagon-ver[=<val>]] \
           [--export-qaic-version[=<val>]] [--no-verify]

Options:
  --name <iface_name>  FastRPC interface name (expects exported <iface_name>_skel_invoke)
  --out <output.so>    Output shared library path (SONAME is set to basename)
  --src <file.c>       Input C source file (repeatable; include kernel + dispatcher .c files)
  -I <incdir>          Additional include search directory (repeatable; also -I<incdir>)
  -D <macro>           Preprocessor macro definition (repeatable; e.g., -D FOO=1 or -DFOO=1)
  --compat-headers     Add include/compat/ (HAP_power.h, HAP_compute_res.h, qurt_*.h shims)
  --toolchain <dir>    Upstream Hexagon LLVM prefix (default: $NPU_TOOLCHAIN_DIR or $HOME/opt/hexagon-llvm)
  --arch <vNN>         Hexagon architecture revision (requires HMX-capable v68+; default: v81)
  --workers <N>        HVX worker-pool mode (default: ${NPU_KIT_WORKERS:-0}; 0 = single-threaded,
                       any >0 e.g. 3 passes -DNPU_KIT_WORKERS=<N> to enable the 7-import QuRT
                       runtime interface in tf_qurt.h — the kernel source itself, e.g.
                       hmx_prefill_dsp.c's #define N_WORKERS 3U, governs actual thread count;
                       also accepts --workers=<N>)
  --add-dt-hexagon-ver[=<val>]
                       Opt-in post-link injection of DT_HEXAGON_VER (0x70000001); default value: 3
                       (off by default; when omitted, output is bit-for-bit plain upstream LLD)
  --export-qaic-version[=<val>]
                       Opt-in export of uint32_t <iface_name>_skel_invoke_qaic_version; default: 0
                       (off by default; decimal or 0x... hex uint32)
  --no-verify          Skip post-link ELF and disassembly verification
  -h, --help           Show this help message
EOF
}

IFACE_NAME=""
OUT_SO=""
SRCS=()
INC_DIRS=()
DEF_FLAGS=()
COMPAT_HEADERS=0
TOOLCHAIN_DIR=""
ARCH="v81"
WORKERS="${NPU_KIT_WORKERS:-0}"
ADD_DT_HEXAGON_VER=0
DT_HEXAGON_VER=""
EXPORT_QAIC_VERSION=0
QAIC_VERSION_RAW=""
VERIFY=1

while [[ $# -gt 0 ]]; do
    case "$1" in
        --name)
            [[ $# -ge 2 ]] || { echo "ERROR: --name requires an argument" >&2; exit 2; }
            IFACE_NAME="$2"
            shift 2
            ;;
        --out)
            [[ $# -ge 2 ]] || { echo "ERROR: --out requires an argument" >&2; exit 2; }
            OUT_SO="$2"
            shift 2
            ;;
        --src)
            [[ $# -ge 2 ]] || { echo "ERROR: --src requires an argument" >&2; exit 2; }
            SRCS+=("$2")
            shift 2
            ;;
        -I)
            [[ $# -ge 2 ]] || { echo "ERROR: -I requires an argument" >&2; exit 2; }
            INC_DIRS+=("$2")
            shift 2
            ;;
        -I*)
            INC_DIRS+=("${1#-I}")
            shift
            ;;
        -D)
            [[ $# -ge 2 ]] || { echo "ERROR: -D requires an argument" >&2; exit 2; }
            DEF_FLAGS+=("-D$2")
            shift 2
            ;;
        -D*)
            DEF_FLAGS+=("$1")
            shift
            ;;
        --compat-headers)
            COMPAT_HEADERS=1
            shift
            ;;
        --toolchain)
            [[ $# -ge 2 ]] || { echo "ERROR: --toolchain requires an argument" >&2; exit 2; }
            TOOLCHAIN_DIR="$2"
            shift 2
            ;;
        --arch)
            [[ $# -ge 2 ]] || { echo "ERROR: --arch requires an argument" >&2; exit 2; }
            ARCH="$2"
            shift 2
            ;;
        --workers)
            [[ $# -ge 2 ]] || { echo "ERROR: --workers requires an argument" >&2; exit 2; }
            WORKERS="$2"
            shift 2
            ;;
        --workers=*)
            WORKERS="${1#--workers=}"
            if [[ -z "${WORKERS}" ]]; then
                echo "ERROR: --workers=<N> requires a non-empty value" >&2
                exit 2
            fi
            shift
            ;;
        --add-dt-hexagon-ver)
            ADD_DT_HEXAGON_VER=1
            DT_HEXAGON_VER="3"
            shift
            ;;
        --add-dt-hexagon-ver=*)
            ADD_DT_HEXAGON_VER=1
            DT_HEXAGON_VER="${1#--add-dt-hexagon-ver=}"
            if [[ -z "${DT_HEXAGON_VER}" ]]; then
                echo "ERROR: --add-dt-hexagon-ver=<val> requires a non-empty value" >&2
                exit 2
            fi
            shift
            ;;
        --export-qaic-version)
            EXPORT_QAIC_VERSION=1
            QAIC_VERSION_RAW="0"
            shift
            ;;
        --export-qaic-version=*)
            EXPORT_QAIC_VERSION=1
            QAIC_VERSION_RAW="${1#--export-qaic-version=}"
            if [[ -z "${QAIC_VERSION_RAW}" ]]; then
                echo "ERROR: --export-qaic-version=<val> requires a non-empty value" >&2
                exit 2
            fi
            shift
            ;;
        --no-verify)
            VERIFY=0
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "ERROR: unknown argument: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

if [[ -z "${IFACE_NAME}" ]]; then
    echo "ERROR: --name <iface_name> is required" >&2
    exit 2
fi
if [[ -z "${OUT_SO}" ]]; then
    echo "ERROR: --out <output.so> is required" >&2
    exit 2
fi
if [[ ${#SRCS[@]} -eq 0 ]]; then
    echo "ERROR: at least one --src <file.c> is required" >&2
    exit 2
fi
if [[ ! "${ARCH}" =~ ^v[0-9]+$ ]]; then
    echo "ERROR: --arch must match v<NN> (e.g., v81), got '${ARCH}'" >&2
    exit 2
fi
if [[ ! "${WORKERS}" =~ ^[0-9]+$ ]]; then
    echo "ERROR: --workers must be a non-negative integer, got '${WORKERS}'" >&2
    exit 2
fi
WORKERS_STRIPPED="${WORKERS#"${WORKERS%%[!0]*}"}"
WORKERS_STRIPPED="${WORKERS_STRIPPED:-0}"
if [[ ${#WORKERS_STRIPPED} -gt 9 ]]; then
    echo "ERROR: --workers value out of range: '${WORKERS}'" >&2
    exit 2
fi
WORKERS_NUM=$((WORKERS_STRIPPED))
if [[ ${WORKERS_NUM} -gt 0 && ${WORKERS_NUM} -ne 3 ]]; then
    echo "[NOTE] --workers=${WORKERS_NUM} enables the 7-import QuRT runtime interface in tf_qurt.h; the kernel source itself (e.g., hmx_prefill_dsp.c's #define N_WORKERS 3U) governs actual worker thread count." >&2
fi

DT_HEXAGON_VER_DEC=""
DT_HEXAGON_VER_HEX=""
SPARE_DYN_LD="${SCRIPT_DIR}/toolchain/dynamic-spare-slot.ld"
ADD_DT_HEX_SCRIPT="${SCRIPT_DIR}/toolchain/add-dt-hexagon-ver.py"
if [[ ${ADD_DT_HEXAGON_VER} -eq 1 ]]; then
    if ! command -v python3 >/dev/null 2>&1; then
        echo "ERROR: python3 is required for --add-dt-hexagon-ver" >&2
        exit 1
    fi
    if [[ ! -f "${SPARE_DYN_LD}" ]]; then
        echo "ERROR: missing linker script fragment: ${SPARE_DYN_LD}" >&2
        exit 1
    fi
    if [[ ! -f "${ADD_DT_HEX_SCRIPT}" ]]; then
        echo "ERROR: missing post-link script: ${ADD_DT_HEX_SCRIPT}" >&2
        exit 1
    fi
    if ! DT_HEXAGON_VER_DEC="$(python3 -c '
import re, sys
s = sys.argv[1].strip()
if not re.match(r"^(0[xX][0-9a-fA-F]+|[0-9]+)$", s):
    sys.exit(1)
v = int(s, 16 if s.startswith(("0x", "0X")) else 10)
if v < 1 or v > 0xFFFFFFFF:
    sys.exit(1)
print(v)
' "${DT_HEXAGON_VER}")"; then
        echo "ERROR: --add-dt-hexagon-ver value must be a uint32 >= 1 (decimal or 0x... hex), got '${DT_HEXAGON_VER}'" >&2
        exit 2
    fi
    DT_HEXAGON_VER_HEX="$(printf '0x%x' "${DT_HEXAGON_VER_DEC}")"
fi

QAIC_VERSION_DEC=""
if [[ ${EXPORT_QAIC_VERSION} -eq 1 ]]; then
    if ! command -v python3 >/dev/null 2>&1; then
        echo "ERROR: python3 is required for --export-qaic-version" >&2
        exit 1
    fi
    if ! QAIC_VERSION_DEC="$(python3 -c '
import re, sys
s = sys.argv[1].strip()
if not re.match(r"^(0[xX][0-9a-fA-F]+|[0-9]+)$", s):
    sys.exit(1)
v = int(s, 16 if s.startswith(("0x", "0X")) else 10)
if v < 0 or v > 0xFFFFFFFF:
    sys.exit(1)
print(v)
' "${QAIC_VERSION_RAW}")"; then
        echo "ERROR: --export-qaic-version value must be a uint32 (decimal or 0x... hex), got '${QAIC_VERSION_RAW}'" >&2
        exit 2
    fi
fi

# Auto-discover toolchain: --toolchain > $NPU_TOOLCHAIN_DIR > $HOME/opt/hexagon-llvm
if [[ -z "${TOOLCHAIN_DIR}" ]]; then
    TOOLCHAIN_DIR="${NPU_TOOLCHAIN_DIR:-${HOME}/opt/hexagon-llvm}"
fi

CLANG_BIN="${TOOLCHAIN_DIR}/bin/clang"
LLD_BIN="${TOOLCHAIN_DIR}/bin/ld.lld"
READELF_BIN="${TOOLCHAIN_DIR}/bin/llvm-readelf"
OBJDUMP_BIN="${TOOLCHAIN_DIR}/bin/llvm-objdump"

for bin in "${CLANG_BIN}" "${LLD_BIN}" "${READELF_BIN}" "${OBJDUMP_BIN}"; do
    if [[ ! -x "${bin}" ]]; then
        echo "ERROR: required toolchain binary not found or not executable: ${bin}" >&2
        echo "       Build the toolchain with: ${SCRIPT_DIR}/toolchain/build-llvm.sh" >&2
        exit 1
    fi
done

CLANG_RES_DIR="$("${CLANG_BIN}" -print-resource-dir)"
BUILTINS_LIB=""
for candidate in \
    "${CLANG_RES_DIR}/lib/generic/libclang_rt.builtins-hexagon.a" \
    "${CLANG_RES_DIR}/lib/hexagon/${ARCH}/libclang_rt.builtins.a"; do
    if [[ -f "${candidate}" ]]; then
        BUILTINS_LIB="${candidate}"
        break
    fi
done

if [[ -z "${BUILTINS_LIB}" ]]; then
    echo "ERROR: Hexagon compiler-rt builtins archive not found under ${CLANG_RES_DIR}/lib" >&2
    echo "       Rebuild with: ${SCRIPT_DIR}/toolchain/build-llvm.sh" >&2
    exit 1
fi

# Load canonical Hexagon flags
export HEXAGON_ARCH="${ARCH}"
# shellcheck source=toolchain/flags.sh
source "${SCRIPT_DIR}/toolchain/flags.sh"

# Convert canonical flag strings to arrays
read -r -a CFLAGS_ARR <<< "${HEXAGON_CFLAGS}"
read -r -a LDFLAGS_ARR <<< "${HEXAGON_LDFLAGS}"

INCLUDE_FLAGS=(
    -nostdinc
    -isystem "${CLANG_RES_DIR}/include"
    -I"${SCRIPT_DIR}/include/freestanding"
    -I"${SCRIPT_DIR}/include"
    -I"${SCRIPT_DIR}/include/fastrpc"
    -I"${SCRIPT_DIR}/dispatcher"
)
if [[ ${COMPAT_HEADERS} -eq 1 ]]; then
    INCLUDE_FLAGS+=(-I"${SCRIPT_DIR}/include/compat")
fi
for inc in ${INC_DIRS[@]+"${INC_DIRS[@]}"}; do
    INCLUDE_FLAGS+=(-I"${inc}")
done

KIT_DEF_FLAGS=()
if [[ ${WORKERS_NUM} -gt 0 ]]; then
    KIT_DEF_FLAGS+=("-DNPU_KIT_WORKERS=${WORKERS_NUM}")
fi
if [[ ${EXPORT_QAIC_VERSION} -eq 1 ]]; then
    KIT_DEF_FLAGS+=("-DNPU_KIT_EXPORT_QAIC_VERSION=1" "-DNPU_KIT_QAIC_VERSION=${QAIC_VERSION_DEC}U")
fi

TMP_OBJ_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_OBJ_DIR}"' EXIT

OBJS=()
idx=0
for src in "${SRCS[@]}"; do
    if [[ ! -f "${src}" ]]; then
        echo "ERROR: source file not found: ${src}" >&2
        exit 1
    fi
    base="$(basename "${src}")"
    obj="${TMP_OBJ_DIR}/$(printf '%02d' "${idx}")_${base%.c}.o"
    echo "[CC ] ${src}"
    "${CLANG_BIN}" "${CFLAGS_ARR[@]}" "${INCLUDE_FLAGS[@]}" ${KIT_DEF_FLAGS[@]+"${KIT_DEF_FLAGS[@]}"} ${DEF_FLAGS[@]+"${DEF_FLAGS[@]}"} -c "${src}" -o "${obj}"
    OBJS+=("${obj}")
    idx=$((idx + 1))
done

OUT_DIR="$(dirname "${OUT_SO}")"
SONAME="$(basename "${OUT_SO}")"
mkdir -p "${OUT_DIR}"

EXTRA_LDFLAGS=()
if [[ ${ADD_DT_HEXAGON_VER} -eq 1 ]]; then
    EXTRA_LDFLAGS+=(-Xlinker -T -Xlinker "${SPARE_DYN_LD}")
fi

echo "[LD ] ${OUT_SO} (soname=${SONAME})"
PATH="${TOOLCHAIN_DIR}/bin:${PATH}" \
    "${CLANG_BIN}" "${LDFLAGS_ARR[@]}" \
    ${EXTRA_LDFLAGS[@]+"${EXTRA_LDFLAGS[@]}"} \
    "-Wl,-soname,${SONAME}" \
    "${OBJS[@]}" \
    "${BUILTINS_LIB}" \
    -o "${OUT_SO}"

if [[ ${ADD_DT_HEXAGON_VER} -eq 1 ]]; then
    echo "[HEX] Injecting DT_HEXAGON_VER=${DT_HEXAGON_VER_HEX} (${DT_HEXAGON_VER_DEC}) into ${OUT_SO}"
    python3 "${ADD_DT_HEX_SCRIPT}" --version "${DT_HEXAGON_VER_DEC}" "${OUT_SO}"
fi

if [[ ${VERIFY} -eq 0 ]]; then
    echo "Built ${OUT_SO} (verification skipped via --no-verify)"
    exit 0
fi

# ---------------------------------------------------------------------------
# Post-link ELF & disassembly verification
# ---------------------------------------------------------------------------
echo "[VRF] Verifying ${OUT_SO} (iface=${IFACE_NAME}, arch=${ARCH})"

FAILURES=0
fail() {
    echo "FAIL: $*" >&2
    FAILURES=$((FAILURES + 1))
}

EXPECTED_EFLAGS="0x${ARCH#v}"
HDR_OUT="$("${READELF_BIN}" -h "${OUT_SO}")"

grep -Eq '^[[:space:]]*Class:[[:space:]]+ELF32$' <<< "${HDR_OUT}" \
    || fail "ELF Class is not ELF32"
grep -Eq '^[[:space:]]*Data:[[:space:]]+.*little endian' <<< "${HDR_OUT}" \
    || fail "ELF Data is not ELFDATA2LSB (little endian)"
grep -Eq '^[[:space:]]*Type:[[:space:]]+DYN[[:space:]]' <<< "${HDR_OUT}" \
    || fail "ELF Type is not DYN (shared object)"
grep -Eq '^[[:space:]]*Machine:[[:space:]]+Qualcomm Hexagon$' <<< "${HDR_OUT}" \
    || fail "ELF Machine is not Qualcomm Hexagon"
grep -Eq "^[[:space:]]*Flags:[[:space:]]+${EXPECTED_EFLAGS}$" <<< "${HDR_OUT}" \
    || fail "ELF Flags does not match ${EXPECTED_EFLAGS} (got: $(grep -E '^[[:space:]]*Flags:' <<< "${HDR_OUT}" || true))"

DYN_OUT="$("${READELF_BIN}" -d "${OUT_SO}")"

grep -F "(SONAME)" <<< "${DYN_OUT}" | grep -Fq "[${SONAME}]" \
    || fail "DT_SONAME does not match [${SONAME}]"
if grep -Fq "(NEEDED)" <<< "${DYN_OUT}"; then
    fail "Unexpected DT_NEEDED entry found in dynamic section"
fi
grep -Fq "(HASH)" <<< "${DYN_OUT}" \
    || fail "Missing SysV DT_HASH in dynamic section"
if grep -Fq "(GNU_HASH)" <<< "${DYN_OUT}"; then
    fail "Unexpected DT_GNU_HASH in dynamic section (must be SysV hash only)"
fi
if ! grep -Eq '\(SYMBOLIC\)|\(FLAGS\)[[:space:]].*SYMBOLIC' <<< "${DYN_OUT}"; then
    fail "Missing DT_SYMBOLIC / DF_SYMBOLIC in dynamic section"
fi
if grep -Eq '\(TEXTREL\)|\(FLAGS\)[[:space:]].*TEXTREL' <<< "${DYN_OUT}"; then
    fail "Unexpected DT_TEXTREL / DF_TEXTREL in dynamic section"
fi
grep -Eq '^[[:space:]]*0x00000000[[:space:]]+\(NULL\)[[:space:]]+0x0[[:space:]]*$' <<< "${DYN_OUT}" \
    || fail "Missing terminating DT_NULL entry in dynamic section"

if [[ ${ADD_DT_HEXAGON_VER} -eq 1 ]]; then
    if ! grep -Eq "^[[:space:]]*0x70000001[[:space:]]+\(HEXAGON_VER\)[[:space:]]+(${DT_HEXAGON_VER_DEC}|${DT_HEXAGON_VER_HEX})[[:space:]]*$" <<< "${DYN_OUT}"; then
        fail "Missing expected DT_HEXAGON_VER (0x70000001) with value ${DT_HEXAGON_VER_DEC} (${DT_HEXAGON_VER_HEX}) in dynamic section"
    fi
else
    if grep -Eq '^[[:space:]]*0x70000001[[:space:]]|\(HEXAGON_VER\)' <<< "${DYN_OUT}"; then
        fail "Unexpected DT_HEXAGON_VER (0x70000001) found when --add-dt-hexagon-ver was not requested"
    fi
fi

SECTIONS_OUT="$("${READELF_BIN}" -S -W "${OUT_SO}")"
PHDR_OUT="$("${READELF_BIN}" -l -W "${OUT_SO}")"
PHDR_ERRORS="$(awk '
    function hex2dec(h,    i, c, v, n) {
        sub(/^0[xX]/, "", h)
        v = 0
        n = length(h)
        for (i = 1; i <= n; i++) {
            c = tolower(substr(h, i, 1))
            v = v * 16 + index("0123456789abcdef", c) - 1
        }
        return v
    }
    FNR == 1 { file_idx++ }
    file_idx == 1 {
        for (i = 1; i <= NF; i++) {
            if ($i == ".dynamic" && $(i + 1) == "DYNAMIC") {
                has_dyn_sec = 1
                dyn_sec_addr = hex2dec($(i + 2))
                dyn_sec_off = hex2dec($(i + 3))
                dyn_sec_size = hex2dec($(i + 4))
                break
            }
        }
        next
    }
    /^Program Headers:/ { in_phdr = 1; next }
    in_phdr && /^[[:space:]]*$/ { in_phdr = 0; next }
    in_phdr && /^Section to Segment mapping:/ { in_phdr = 0; next }
    !in_phdr { next }
    $1 == "Type" { next }
    { n_total++ }
    $1 == "GNU_RELRO" { has_relro = 1; next }
    $1 == "GNU_STACK" { has_stack = 1; next }
    $1 == "PHDR" { n_phdr++; next }
    $1 == "DYNAMIC" {
        n_dynamic++
        dyn_phdr_off = hex2dec($2)
        dyn_phdr_vaddr = hex2dec($3)
        dyn_phdr_filesz = hex2dec($5)
        dyn_phdr_memsz = hex2dec($6)
        next
    }
    $1 == "LOAD" {
        n_load++
        align = $NF
        flg = ""
        for (i = 7; i < NF; i++) {
            flg = (flg == "" ? $i : flg " " $i)
        }
        if (flg ~ /W/ && flg ~ /E/) {
            has_rwe = 1
        }
        if (flg == "R E") {
            n_rx++
        } else if (flg == "RW") {
            n_rw++
        } else {
            other_flg = (other_flg == "" ? flg : other_flg "," flg)
        }
        if (tolower(align) != "0x1000") {
            bad_align = (bad_align == "" ? align : bad_align "," align)
        }
    }
    END {
        if (has_rwe) print "RWE PT_LOAD segment present"
        if (has_relro) print "Unexpected GNU_RELRO program header present"
        if (has_stack) print "Unexpected GNU_STACK program header present"
        if (n_total != 4 || n_phdr != 1 || n_dynamic != 1 || n_load != 2 || n_rx != 1 || n_rw != 1) {
            print "Expected exactly 4 PHDRs (1 PHDR, 1 LOAD R E, 1 LOAD RW, 1 DYNAMIC), got total=" (n_total + 0) " PHDR=" (n_phdr + 0) " LOAD=" (n_load + 0) " (RX=" (n_rx + 0) ",RW=" (n_rw + 0) ") DYNAMIC=" (n_dynamic + 0) (other_flg != "" ? " other=" other_flg : "")
        }
        if (bad_align != "") {
            print "Expected PT_LOAD alignment 0x1000, got: " bad_align
        }
        if (n_dynamic == 1) {
            if (dyn_phdr_filesz != dyn_phdr_memsz) {
                print "PT_DYNAMIC FileSiz (" dyn_phdr_filesz ") != MemSiz (" dyn_phdr_memsz ")"
            }
            if (!has_dyn_sec) {
                print "Missing .dynamic SHT_DYNAMIC section header"
            } else if (dyn_phdr_vaddr != dyn_sec_addr || dyn_phdr_off != dyn_sec_off || dyn_phdr_filesz != dyn_sec_size) {
                print "PT_DYNAMIC (vaddr=" dyn_phdr_vaddr ", off=" dyn_phdr_off ", size=" dyn_phdr_filesz ") != .dynamic section (addr=" dyn_sec_addr ", off=" dyn_sec_off ", size=" dyn_sec_size ")"
            }
        }
    }
' <(printf '%s\n' "${SECTIONS_OUT}") <(printf '%s\n' "${PHDR_OUT}"))"

if [[ -n "${PHDR_ERRORS}" ]]; then
    while IFS= read -r err; do
        [[ -n "${err}" ]] && fail "${err}"
    done <<< "${PHDR_ERRORS}"
fi

DYNSYM_OUT="$("${READELF_BIN}" --dyn-syms -W "${OUT_SO}")"
EXPECTED_INVOKE="${IFACE_NAME}_skel_invoke"

if ! awk -v sym="${EXPECTED_INVOKE}" '
    $1 ~ /^[0-9]+:$/ && $4 == "FUNC" && $5 == "GLOBAL" && $6 == "DEFAULT" && $7 != "UND" && $8 == sym { found = 1 }
    END { exit(found ? 0 : 1) }
' <<< "${DYNSYM_OUT}"; then
    fail "Expected exported FUNC GLOBAL DEFAULT symbol '${EXPECTED_INVOKE}' not found in .dynsym"
fi

EXPECTED_QAIC_VER_SYM="${IFACE_NAME}_skel_invoke_qaic_version"
if [[ ${EXPORT_QAIC_VERSION} -eq 1 ]]; then
    if ! awk -v sym="${EXPECTED_QAIC_VER_SYM}" '
        $1 ~ /^[0-9]+:$/ && ($3 == "4" || tolower($3) == "0x4") && $4 == "OBJECT" && $5 == "GLOBAL" && $6 == "DEFAULT" && $7 != "UND" && $8 == sym { found = 1 }
        END { exit(found ? 0 : 1) }
    ' <<< "${DYNSYM_OUT}"; then
        fail "Expected exported OBJECT GLOBAL DEFAULT size-4 symbol '${EXPECTED_QAIC_VER_SYM}' not found in .dynsym"
    fi
else
    if awk -v sym="${EXPECTED_QAIC_VER_SYM}" '
        $1 ~ /^[0-9]+:$/ && $8 == sym { found = 1 }
        END { exit(found ? 0 : 1) }
    ' <<< "${DYNSYM_OUT}"; then
        fail "Unexpected '${EXPECTED_QAIC_VER_SYM}' symbol found in .dynsym when --export-qaic-version was not requested"
    fi
fi

UNRESOLVED_HEXAGON="$(awk '
    $1 ~ /^[0-9]+:$/ && $7 == "UND" && $8 ~ /^__hexagon/ { print $8 }
' <<< "${DYNSYM_OUT}")"
if [[ -n "${UNRESOLVED_HEXAGON}" ]]; then
    fail "Unresolved __hexagon* compiler helper(s) in .dynsym: ${UNRESOLVED_HEXAGON}"
fi

if [[ ${WORKERS_NUM} -eq 0 ]]; then
    UNRESOLVED_QURT="$(awk '
        $1 ~ /^[0-9]+:$/ && $7 == "UND" && $8 ~ /^qurt_/ { print $8 }
    ' <<< "${DYNSYM_OUT}")"
    if [[ -n "${UNRESOLVED_QURT}" ]]; then
        fail "Unresolved qurt_* symbol(s) in .dynsym: ${UNRESOLVED_QURT}"
    fi
else
    ALLOWED_QURT_RE='^(qurt_thread_get_id|qurt_thread_get_priority|qurt_thread_create|qurt_thread_join|qurt_futex_wait|qurt_futex_wake|qurt_hvx_unlock)$'
    DISALLOWED_QURT="$(awk -v re="${ALLOWED_QURT_RE}" '
        $1 ~ /^[0-9]+:$/ && $7 == "UND" && $8 ~ /^qurt_/ && $8 !~ re { print $8 }
    ' <<< "${DYNSYM_OUT}")"
    if [[ -n "${DISALLOWED_QURT}" ]]; then
        fail "Disallowed unresolved qurt_* symbol(s) in .dynsym (only the 7 Section-2 imports are permitted): ${DISALLOWED_QURT}"
    fi
fi

LIBM_REGEX='^(exp|expf|expl|exp2|exp2f|expm1|expm1f|log|logf|logl|log2|log2f|log10|log10f|log1p|log1pf|sqrt|sqrtf|sqrtl|cbrt|cbrtf|pow|powf|powl|hypot|hypotf|sin|sinf|sinl|cos|cosf|cosl|tan|tanf|tanl|asin|asinf|acos|acosf|atan|atanf|atan2|atan2f|sinh|sinhf|cosh|coshf|tanh|tanhf|asinh|asinhf|acosh|acoshf|atanh|atanhf|erf|erff|erfc|erfcf|lgamma|lgammaf|tgamma|tgammaf|ceil|ceilf|floor|floorf|trunc|truncf|round|roundf|lround|lroundf|llround|llroundf|rint|rintf|nearbyint|nearbyintf|fabs|fabsf|fabsl|fmod|fmodf|remainder|remainderf|copysign|copysignf|fma|fmaf|fmax|fmaxf|fmin|fminf|fdim|fdimf|ldexp|ldexpf|frexp|frexpf|modf|modff|scalbn|scalbnf|ilogb|ilogbf|logb|logbf|nextafter|nextafterf|nan|nanf)$'
UNRESOLVED_LIBM="$(awk -v re="${LIBM_REGEX}" '
    $1 ~ /^[0-9]+:$/ && $7 == "UND" && $8 ~ re { print $8 }
' <<< "${DYNSYM_OUT}")"
if [[ -n "${UNRESOLVED_LIBM}" ]]; then
    fail "Unresolved libm symbol(s) in .dynsym: ${UNRESOLVED_LIBM}"
fi

DISASM_OUT="$("${OBJDUMP_BIN}" -d "--mcpu=hexagon${ARCH}" "--mattr=+hmx,+hvx${ARCH},+hvx-length128b" "${OUT_SO}")"

# 1) Every individual input object file must have zero <unknown> instructions.
for obj in "${OBJS[@]}"; do
    OBJ_DISASM="$("${OBJDUMP_BIN}" -d "--mcpu=hexagon${ARCH}" "--mattr=+hmx,+hvx${ARCH},+hvx-length128b" "${obj}")"
    OBJ_UNK="$(grep -F '<unknown>' <<< "${OBJ_DISASM}" || true)"
    if [[ -n "${OBJ_UNK}" ]]; then
        fail "Object ${obj} disassembly contains <unknown> instructions:
$(head -n 10 <<< "${OBJ_UNK}")"
    fi
done

# 2) In the linked .so, zero <unknown> instructions may appear inside any FUNC
#    symbol or .plt, and no non-zero <unknown> word may appear anywhere.
#    (LLD's Hexagon backend does not override trapInstr, so it zero-fills 4-12B
#    inter-object .text alignment gaps strictly outside function bodies with
#    0x00000000.)
SYMTAB_OUT="$("${READELF_BIN}" -s -W "${OUT_SO}")"
BAD_UNKNOWN="$(awk '
    function hex2dec(h,    i, c, v, n) {
        sub(/^0[xX]/, "", h)
        v = 0
        n = length(h)
        for (i = 1; i <= n; i++) {
            c = tolower(substr(h, i, 1))
            v = v * 16 + index("0123456789abcdef", c) - 1
        }
        return v
    }
    FNR == 1 { file_idx++ }
    file_idx == 1 {
        # Parse FUNC ranges from .symtab/.dynsym: Value Size Type
        if ($1 ~ /^[0-9]+:$/ && $4 == "FUNC" && $7 != "UND") {
            start = hex2dec($2)
            size = ($3 ~ /^0[xX]/) ? hex2dec($3) : ($3 + 0)
            if (size > 0) {
                n_ranges++
                r_start[n_ranges] = start
                r_end[n_ranges] = start + size
            }
        }
        next
    }
    file_idx == 2 {
        # Parse .plt address range from section headers
        for (i = 1; i <= NF; i++) {
            if ($i == ".plt" && $(i + 1) == "PROGBITS") {
                start = hex2dec($(i + 2))
                size = hex2dec($(i + 4))
                if (size > 0) {
                    n_ranges++
                    r_start[n_ranges] = start
                    r_end[n_ranges] = start + size
                }
                break
            }
        }
        next
    }
    /<unknown>/ {
        line = $0
        # Non-zero unknown encoding is always an error
        if (line !~ /00000000[[:space:]]+<unknown>/) {
            print line
            next
        }
        addr_tok = $1
        if (addr_tok ~ /^[0-9a-fA-F]+:$/) {
            sub(/:$/, "", addr_tok)
            addr = hex2dec(addr_tok)
            for (i = 1; i <= n_ranges; i++) {
                if (addr >= r_start[i] && addr < r_end[i]) {
                    print line
                    next
                }
            }
        } else {
            print line
        }
    }
' <(printf '%s\n' "${SYMTAB_OUT}") <(printf '%s\n' "${SECTIONS_OUT}") <(printf '%s\n' "${DISASM_OUT}"))"

if [[ -n "${BAD_UNKNOWN}" ]]; then
    fail "Linked disassembly contains unexpected <unknown> instructions:
$(head -n 10 <<< "${BAD_UNKNOWN}")"
fi

if [[ ${FAILURES} -gt 0 ]]; then
    echo "ERROR: verification failed with ${FAILURES} error(s) for ${OUT_SO}" >&2
    exit 1
fi

SIZE_BYTES="$(wc -c < "${OUT_SO}")"
OPT_SUMMARY=""
if [[ ${WORKERS_NUM} -gt 0 ]]; then
    OPT_SUMMARY+=", workers=${WORKERS_NUM}"
fi
if [[ ${ADD_DT_HEXAGON_VER} -eq 1 ]]; then
    OPT_SUMMARY+=", DT_HEXAGON_VER=${DT_HEXAGON_VER_HEX}"
fi
if [[ ${EXPORT_QAIC_VERSION} -eq 1 ]]; then
    OPT_SUMMARY+=", ${EXPECTED_QAIC_VER_SYM}=${QAIC_VERSION_DEC}"
fi
QURT_SUMMARY="0 qurt_*"
if [[ ${WORKERS_NUM} -gt 0 ]]; then
    QURT_COUNT="$(awk '$1 ~ /^[0-9]+:$/ && $7 == "UND" && $8 ~ /^qurt_/ { c++ } END { print c + 0 }' <<< "${DYNSYM_OUT}")"
    QURT_SUMMARY="${QURT_COUNT} allowed qurt_*"
fi
echo "PASS: ${OUT_SO} (${SIZE_BYTES} bytes) — ELF32/LE/DYN/Hexagon ${EXPECTED_EFLAGS}, SONAME=${SONAME}, 0 DT_NEEDED, DT_HASH, DT_SYMBOLIC, 0 TEXTREL, 4 PHDRs (PHDR + 2 PT_LOAD R E/RW @ 0x1000 + DYNAMIC, 0 RELRO/GNU_STACK)${OPT_SUMMARY}, ${EXPECTED_INVOKE} exported, ${QURT_SUMMARY}, 0 __hexagon*/libm/<unknown>"
