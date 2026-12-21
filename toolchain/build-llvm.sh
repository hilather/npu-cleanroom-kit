#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# Clean-room reproducible builder for upstream LLVM + Clang + LLD + Hexagon v81
# compiler-rt builtins from the pinned llvm-project commit in LLVM_PIN.txt.
#
# Environment overrides:
#   PREFIX        Install prefix (default: $HOME/opt/hexagon-llvm)
#   WORKDIR       Checkout & build directory (default: $HOME/llvm-hexagon-cleanroom)
#   JOBS          Parallel compile jobs (default: nproc)
#   LINK_JOBS     Parallel link jobs for LLVM/Clang/LLD (default: 2)
#   HEXAGON_ARCH  Hexagon ISA revision for compiler-rt builtins (default: v81)
#   LLVM_REPO     Upstream llvm-project Git URL (default from LLVM_PIN.txt)
#   LLVM_COMMIT   Upstream llvm-project Git SHA (default from LLVM_PIN.txt)
#   HOST_CC       Host C compiler override (optional; auto-detects clang if present)
#   HOST_CXX      Host C++ compiler override (optional; auto-detects clang++ if present)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PIN_FILE="${SCRIPT_DIR}/LLVM_PIN.txt"

if [[ ! -f "${PIN_FILE}" ]]; then
    echo "ERROR: missing ${PIN_FILE}" >&2
    exit 1
fi

# Load pinned defaults without clobbering caller-supplied environment overrides.
PIN_LLVM_REPO=""
PIN_LLVM_COMMIT=""
while IFS='=' read -r key val || [[ -n "${key}" ]]; do
    [[ -z "${key}" || "${key}" == \#* ]] && continue
    val="${val%\"}"
    val="${val#\"}"
    case "${key}" in
        LLVM_REPO)   PIN_LLVM_REPO="${val}" ;;
        LLVM_COMMIT) PIN_LLVM_COMMIT="${val}" ;;
    esac
done < "${PIN_FILE}"

LLVM_REPO="${LLVM_REPO:-${PIN_LLVM_REPO}}"
LLVM_COMMIT="${LLVM_COMMIT:-${PIN_LLVM_COMMIT}}"
PREFIX="${PREFIX:-${HOME}/opt/hexagon-llvm}"
WORKDIR="${WORKDIR:-${HOME}/llvm-hexagon-cleanroom}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"
LINK_JOBS="${LINK_JOBS:-2}"
HEXAGON_ARCH="${HEXAGON_ARCH:-v81}"

SRC_DIR="${WORKDIR}/src"
BUILD_LLVM_DIR="${WORKDIR}/build"
BUILD_CRT_DIR="${WORKDIR}/build-compiler-rt"

if [[ -z "${LLVM_REPO}" || -z "${LLVM_COMMIT}" ]]; then
    echo "ERROR: LLVM_REPO or LLVM_COMMIT is empty" >&2
    exit 1
fi
if [[ ! "${HEXAGON_ARCH}" =~ ^v[0-9]+$ ]]; then
    echo "ERROR: HEXAGON_ARCH must match v<NN> (e.g., v81), got '${HEXAGON_ARCH}'" >&2
    exit 2
fi

for tool in git cmake ninja python3; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        echo "ERROR: required host tool '${tool}' not found in PATH" >&2
        exit 1
    fi
done

echo "=== npu-cleanroom-kit: Building pinned upstream Hexagon LLVM ==="
echo "  LLVM_REPO    : ${LLVM_REPO}"
echo "  LLVM_COMMIT  : ${LLVM_COMMIT}"
echo "  PREFIX       : ${PREFIX}"
echo "  WORKDIR      : ${WORKDIR}"
echo "  HEXAGON_ARCH : ${HEXAGON_ARCH}"
echo "  JOBS         : ${JOBS} (LINK_JOBS=${LINK_JOBS})"

mkdir -p "${WORKDIR}" "${PREFIX}"

# ---------------------------------------------------------------------------
# 1. Fetch exact pinned llvm-project commit (shallow fetch, no full history)
# ---------------------------------------------------------------------------
if [[ ! -d "${SRC_DIR}/.git" ]]; then
    mkdir -p "${SRC_DIR}"
    git -C "${SRC_DIR}" init -q
    git -C "${SRC_DIR}" remote add origin "${LLVM_REPO}"
else
    git -C "${SRC_DIR}" remote set-url origin "${LLVM_REPO}"
fi

CURRENT_HEAD="$(git -C "${SRC_DIR}" rev-parse HEAD 2>/dev/null || true)"
if [[ "${CURRENT_HEAD}" != "${LLVM_COMMIT}" ]]; then
    echo "=== Fetching llvm-project commit ${LLVM_COMMIT} ==="
    git -C "${SRC_DIR}" fetch --depth 1 origin "${LLVM_COMMIT}"
    git -C "${SRC_DIR}" checkout --force FETCH_HEAD
fi

ACTUAL_HEAD="$(git -C "${SRC_DIR}" rev-parse HEAD)"
if [[ "${ACTUAL_HEAD}" != "${LLVM_COMMIT}" ]]; then
    echo "ERROR: expected checkout ${LLVM_COMMIT}, got ${ACTUAL_HEAD}" >&2
    exit 1
fi
echo "Verified llvm-project HEAD: ${ACTUAL_HEAD}"

# ---------------------------------------------------------------------------
# 2. Configure, build, and install Hexagon-only LLVM + Clang + LLD distribution
# ---------------------------------------------------------------------------
HOST_COMPILER_ARGS=()
if [[ -n "${HOST_CC:-}" || -n "${HOST_CXX:-}" ]]; then
    if [[ -n "${HOST_CC:-}" ]]; then
        HOST_COMPILER_ARGS+=("-DCMAKE_C_COMPILER=${HOST_CC}")
    fi
    if [[ -n "${HOST_CXX:-}" ]]; then
        HOST_COMPILER_ARGS+=("-DCMAKE_CXX_COMPILER=${HOST_CXX}")
    fi
elif command -v clang >/dev/null 2>&1 && command -v clang++ >/dev/null 2>&1; then
    HOST_COMPILER_ARGS+=("-DCMAKE_C_COMPILER=$(command -v clang)")
    HOST_COMPILER_ARGS+=("-DCMAKE_CXX_COMPILER=$(command -v clang++)")
fi

if command -v ld.lld >/dev/null 2>&1; then
    HOST_COMPILER_ARGS+=("-DLLVM_USE_LINKER=lld")
elif command -v ld.gold >/dev/null 2>&1; then
    HOST_COMPILER_ARGS+=("-DLLVM_USE_LINKER=gold")
fi

DIST_COMPONENTS=(
    clang
    lld
    clang-resource-headers
    llvm-objdump
    llvm-readobj
    llvm-readelf
    llvm-ar
    llvm-ranlib
    llvm-nm
    llvm-objcopy
    llvm-strip
    llvm-config
    llvm-size
    llvm-strings
)
DIST_COMPONENTS_STR="$(IFS=';'; echo "${DIST_COMPONENTS[*]}")"

echo "=== Configuring LLVM + Clang + LLD (Hexagon target) ==="
cmake -G Ninja \
    -S "${SRC_DIR}/llvm" \
    -B "${BUILD_LLVM_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
    -DLLVM_TARGETS_TO_BUILD="Hexagon" \
    -DLLVM_ENABLE_PROJECTS="clang;lld" \
    -DCLANG_ENABLE_CIR=OFF \
    -DLLVM_INCLUDE_TESTS=OFF \
    -DLLVM_BUILD_TESTS=OFF \
    -DLLVM_INCLUDE_EXAMPLES=OFF \
    -DLLVM_BUILD_EXAMPLES=OFF \
    -DLLVM_INCLUDE_BENCHMARKS=OFF \
    -DLLVM_BUILD_BENCHMARKS=OFF \
    -DLLVM_PARALLEL_LINK_JOBS="${LINK_JOBS}" \
    -DLLVM_DISTRIBUTION_COMPONENTS="${DIST_COMPONENTS_STR}" \
    ${HOST_COMPILER_ARGS[@]+"${HOST_COMPILER_ARGS[@]}"}

echo "=== Building and installing LLVM distribution ==="
ninja -C "${BUILD_LLVM_DIR}" -j "${JOBS}" install-distribution

# ---------------------------------------------------------------------------
# 3. Cross-build Hexagon compiler-rt builtins (-fPIC, hidden symbols)
# ---------------------------------------------------------------------------
CLANG_BIN="${PREFIX}/bin/clang"
CLANGXX_BIN="${PREFIX}/bin/clang++"
CLANG_RES_DIR="$("${CLANG_BIN}" -print-resource-dir)"

echo "=== Configuring Hexagon ${HEXAGON_ARCH} compiler-rt builtins ==="
echo "  CLANG_RES_DIR: ${CLANG_RES_DIR}"

cmake -G Ninja \
    -S "${SRC_DIR}/compiler-rt/lib/builtins" \
    -B "${BUILD_CRT_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Generic \
    -DCMAKE_SYSTEM_PROCESSOR=hexagon \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER="${CLANG_BIN}" \
    -DCMAKE_ASM_COMPILER="${CLANG_BIN}" \
    -DCMAKE_CXX_COMPILER="${CLANGXX_BIN}" \
    -DCMAKE_AR="${PREFIX}/bin/llvm-ar" \
    -DCMAKE_RANLIB="${PREFIX}/bin/llvm-ranlib" \
    -DCMAKE_NM="${PREFIX}/bin/llvm-nm" \
    -DCMAKE_LINKER="${PREFIX}/bin/ld.lld" \
    -DCMAKE_C_COMPILER_TARGET=hexagon-unknown-elf \
    -DCMAKE_ASM_COMPILER_TARGET=hexagon-unknown-elf \
    -DCMAKE_CXX_COMPILER_TARGET=hexagon-unknown-elf \
    -DCMAKE_C_FLAGS="-mcpu=hexagon${HEXAGON_ARCH} -fPIC -O2" \
    -DCMAKE_ASM_FLAGS="-mcpu=hexagon${HEXAGON_ARCH} -fPIC" \
    -DCOMPILER_RT_BAREMETAL_BUILD=ON \
    -DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON \
    -DCOMPILER_RT_BUILTINS_ENABLE_PIC=ON \
    -DCOMPILER_RT_BUILTINS_HIDE_SYMBOLS=ON \
    -DCOMPILER_RT_EXCLUDE_ATOMIC_BUILTIN=ON \
    -DCOMPILER_RT_INCLUDE_TESTS=OFF \
    -DCOMPILER_RT_USE_LIBC_MATH=OFF \
    -DCMAKE_INSTALL_PREFIX="${CLANG_RES_DIR}"

echo "=== Building and installing Hexagon compiler-rt builtins ==="
ninja -C "${BUILD_CRT_DIR}" -j "${JOBS}" install

BUILTINS_GENERIC="${CLANG_RES_DIR}/lib/generic/libclang_rt.builtins-hexagon.a"
if [[ ! -f "${BUILTINS_GENERIC}" ]]; then
    echo "ERROR: expected ${BUILTINS_GENERIC} after compiler-rt install" >&2
    exit 1
fi

# Create -rtlib=compiler-rt driver lookup symlink for hexagon/<arch>
mkdir -p "${CLANG_RES_DIR}/lib/hexagon/${HEXAGON_ARCH}"
ln -sfn "../../generic/libclang_rt.builtins-hexagon.a" \
    "${CLANG_RES_DIR}/lib/hexagon/${HEXAGON_ARCH}/libclang_rt.builtins.a"

echo "=== Hexagon LLVM toolchain ready ==="
"${CLANG_BIN}" --version
ls -la "${BUILTINS_GENERIC}" "${CLANG_RES_DIR}/lib/hexagon/${HEXAGON_ARCH}/libclang_rt.builtins.a"
