# npu-cleanroom-kit

A clean-room, open-source toolchain setup, minimal DSP headers, FastRPC skeleton
dispatcher, and build/verification kit for compiling Qualcomm Hexagon v81 + HVX
+ HMX shared objects (`.so`) using **only upstream LLVM (Clang, LLD,
compiler-rt)** and public documentation — with **zero Qualcomm Hexagon SDK
dependencies** and no `qaic`.

It is the build kit for the NPU prompt-prefill path of
[TritSpeed](https://github.com/hilather/tritspeed-android). The NPU math kernels
live in that repository; this kit compiles, links, and verifies them into
cDSP-loadable skeleton `.so` libraries.

## Clean-Room Rule

Everything in this repository is written from public unauthenticated
documentation, compatible open-source code, our own application wire contracts,
and — for the opt-in QuRT worker-pool interface and loader-compatibility flags
— a project-internal two-team behaviour-only ABI specification
(`WORKER-POOL-SPEC.md`). No Qualcomm Hexagon SDK files, headers, libraries,
`qaic` outputs, SDK-built `.so` binaries, SDK disassemblies, or sign-in-gated
documentation were opened, consulted, or copied by any implementer of this
repository. See [PROVENANCE.md](PROVENANCE.md) for the complete source log and
[NOTICE](NOTICE) for third-party notices.

## Directory Layout

```
npu-cleanroom-kit/
├── build.sh                     # General Hexagon v81 skel builder + ELF/HMX verifier
├── toolchain/
│   ├── LLVM_PIN.txt             # Pinned upstream llvm-project commit (post-HMX main)
│   ├── build-llvm.sh            # Reproducible LLVM/Clang/LLD + compiler-rt builder
│   ├── flags.sh                 # Canonical Hexagon v81/HVX/HMX Clang & LLD flags
│   ├── dynamic-spare-slot.ld    # Optional LLD OVERWRITE_SECTIONS spare DT_NULL slot
│   └── add-dt-hexagon-ver.py    # Optional post-link DT_HEXAGON_VER injector
├── include/
│   ├── tf_hap.h                 # Clean-room HAP_power + HAP_compute_res ABI header
│   ├── tf_qurt.h                # Clean-room QuRT header (default single-threaded; opt-in NPU_KIT_WORKERS=3)
│   ├── compat/                  # Optional forwarding shims (HAP_*.h, qurt_*.h)
│   ├── fastrpc/                 # BSD-3-Clause quic/fastrpc (AEEStdDef/Err, remote.h)
│   └── freestanding/            # Minimal C11 string.h, stdlib.h, sys/types.h
├── dispatcher/
│   ├── fastrpc_dispatch.h       # Overflow-safe FastRPC scalar/sequence unpack helpers
│   ├── hmx_prefill.spec.json    # Declarative wire-contract spec for hmx_prefill
│   ├── hmx_prefill.h            # Interface header for hmx_prefill
│   └── hmx_prefill_skel.c       # Hand-written FastRPC dispatcher (no qaic)
├── tests/
│   ├── run_host_tests.sh        # Host ASan+UBSan, TSan+pthread, & freestanding Hexagon compile tests
│   ├── run_hexagon_link_tests.sh # Full Hexagon v81 link, ELF & HMX packet tests
│   ├── smoke_skel/              # Minimal self-contained HMX tile smoke skeleton
│   ├── test_dt_hexagon_ver.py   # Unit tests for post-link DT_HEXAGON_VER injection
│   ├── test_worker_pool_tsan.c  # Host pthread mock + ThreadSanitizer 3-worker HVX pool tests
│   └── test_*.c                 # Dispatcher, HAP ABI, and QuRT fallback unit tests
├── PROVENANCE.md                # Full clean-room provenance log
├── NOTICE                       # BSD-3-Clause & Apache-2.0 WITH LLVM-exception notices
└── LICENSE                      # MIT License
```

## Toolchain Setup

Hexagon v81 HMX instructions landed on upstream LLVM `main` (LLVM 24) after the
LLVM 23 release branch. `toolchain/LLVM_PIN.txt` pins upstream `llvm-project` at
commit `810d3e44e2c24561d4022fe09e1ec738edcd682c` (past `72a04b85b2`, which
completed upstream HMX ISA/intrinsics PRs #222340–#251177).

Build and install the pinned Hexagon-only Clang, LLD, LLVM binutils, and `-fPIC`
`compiler-rt` builtins into `$HOME/opt/hexagon-llvm`:

```bash
./toolchain/build-llvm.sh
```

Environment overrides: `PREFIX` (default `$HOME/opt/hexagon-llvm`), `WORKDIR`
(default `$HOME/llvm-hexagon-cleanroom`), `JOBS` (default `nproc`), `LINK_JOBS`
(default `2`).

## Building a Hexagon Skeleton `.so`

`build.sh` compiles DSP kernel and dispatcher C sources in freestanding mode
(`-nostdinc -ffreestanding -fPIC -fvisibility=hidden`), links with upstream
`ld.lld` (`-shared -nostdlib -Wl,--hash-style=sysv -Wl,-Bsymbolic`) and
`libclang_rt.builtins-hexagon.a` (no `-lm`, no `HEXAGON_SDK_ROOT`), and runs
post-link ELF, symbol, and disassembly verification automatically.

Build the built-in smoke skeleton:

```bash
./build.sh \
  --name npu_smoke \
  --out /tmp/libnpu_smoke_skel.so \
  --src tests/smoke_skel/smoke_dsp.c \
  --src tests/smoke_skel/smoke_skel.c \
  -I tests/smoke_skel
```

Build TritSpeed's `libhmx_prefill_skel.so` using `--compat-headers`:

```bash
./build.sh \
  --name hmx_prefill \
  --out /tmp/libhmx_prefill_skel.so \
  --compat-headers \
  --src /path/to/hmx_prefill_dsp.c \
  --src dispatcher/hmx_prefill_skel.c \
  -I /path/to/hmx_headers_dir
```

Every verified build checks:
- `ELF32`, little-endian (`ELFDATA2LSB`), `DYN`, `Qualcomm Hexagon`, `Flags: 0x81`
- Matching `DT_SONAME`, zero `DT_NEEDED`, SysV `DT_HASH`, zero `DT_GNU_HASH`, `DF_SYMBOLIC`, zero `TEXTREL`
- Exact 4 PHDRs (`PHDR`, `LOAD R E @ 0x1000`, `LOAD RW @ 0x1000`, `DYNAMIC`), zero `GNU_RELRO`/`GNU_STACK`/`RWE`, consistent `PT_DYNAMIC` / `.dynamic`
- `<name>_skel_invoke` exported (`FUNC GLOBAL DEFAULT`)
- Zero unresolved `__hexagon*` or `libm` symbols; zero `qurt_*` imports by default (`--workers 0`), or strictly the exact 7 allowed Section-2 QuRT imports when `--workers <N>` (`N > 0`) is enabled
- Zero `<unknown>` instructions in every compiled `.o` file and inside all `FUNC` symbols and `.plt`

### Opt-In Worker Pool & Loader-Compatibility Flags

All three flags below are **OFF by default** so the default build stays
bit-identical to a plain single-threaded upstream LLD `.so`:

1. **`--workers <N>` / `--workers=<N>` (default: `${NPU_KIT_WORKERS:-0}`, e.g. `--workers 3`):**
   Passes `-DNPU_KIT_WORKERS=<N>`. Any `NPU_KIT_WORKERS > 0` enables the
   7-import clean-room QuRT runtime interface in `include/tf_qurt.h` (authored
   solely from the two-team behaviour-only specification `WORKER-POOL-SPEC.md`
   and `hmx_prefill_dsp.c`), while the kernel source itself (e.g.
   `hmx_prefill_dsp.c`'s `#define N_WORKERS 3U`) governs the actual worker
   thread count. The 64-byte `qurt_thread_attr_t` record is populated by inline
   stores (zero `qurt_thread_attr_*` imports), and `.dynsym` imports strictly
   the exact 7 DSP runtime functions (`qurt_thread_get_id`,
   `qurt_thread_get_priority`, `qurt_thread_create`, `qurt_thread_join`,
   `qurt_futex_wait`, `qurt_futex_wake`, `qurt_hvx_unlock`).
2. **`--add-dt-hexagon-ver[=<val>]` (default OFF; default value `3`):**
   Passes `-Xlinker -T -Xlinker toolchain/dynamic-spare-slot.ld` (an LLD
   `OVERWRITE_SECTIONS` fragment that reserves one extra 8-byte `DT_NULL` slot
   inside `.dynamic` while preserving LLD's exact 4-PHDR layout) and runs
   `toolchain/add-dt-hexagon-ver.py` to write `DT_HEXAGON_VER` (`0x70000001`)
   in-place with zero section shifting or relocation patching.
3. **`--export-qaic-version[=<val>]` (default OFF; default value `0`):**
   Passes `-DNPU_KIT_EXPORT_QAIC_VERSION=1 -DNPU_KIT_QAIC_VERSION=<val>U` to
   export `uint32_t <iface>_skel_invoke_qaic_version` (`OBJECT GLOBAL DEFAULT`,
   size 4) in case the cDSP loader checks for the version symbol.

Example combining all three opt-in flags:

```bash
./build.sh \
  --name hmx_prefill \
  --out /tmp/libhmx_prefill_skel.so \
  --compat-headers \
  --workers 3 \
  --add-dt-hexagon-ver \
  --export-qaic-version \
  --src /path/to/hmx_prefill_dsp.c \
  --src dispatcher/hmx_prefill_skel.c \
  -I /path/to/hmx_headers_dir
```

## Running Tests

Host unit tests (ASan + UBSan and ThreadSanitizer + `pthread` worker-pool tests
at `-O0` and `-O2`, `-Wall -Wextra -Werror -Wpedantic`, plus freestanding
Hexagon v81 compile and symbol-binding checks):

```bash
HEXAGON_CLANG=$HOME/opt/hexagon-llvm/bin/clang \
LLVM_READELF=$HOME/opt/hexagon-llvm/bin/llvm-readelf \
./tests/run_host_tests.sh
```

End-to-end Hexagon v81 link, ELF invariant, and HMX VLIW packet-pairing tests
(optionally also builds and verifies TritSpeed's `libhmx_prefill_skel.so`
across default, `--add-dt-hexagon-ver`, `--workers 3`, `--export-qaic-version`,
and combined modes when `TRITSPEED_DIR` is provided):

```bash
NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm ./tests/run_hexagon_link_tests.sh
NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm TRITSPEED_DIR=/path/to/tritspeed-android ./tests/run_hexagon_link_tests.sh
```

## QuRT Worker Pool & On-Device Status

Qualcomm's QuRT RTOS documentation (`80-VB419-178`) is behind a sign-in gate, so
no gated docs or SDK headers were consulted:
- By default (`NPU_KIT_WORKERS=0`), `include/tf_qurt.h` uses the clean-room
  single-threaded fallback (`qurt_thread_create()` returns `-1`, zero `qurt_*`
  imports).
- With any `NPU_KIT_WORKERS > 0` (e.g. `build.sh --workers 3`),
  `include/tf_qurt.h` exposes the 7-import clean-room QuRT runtime interface
  specified in the two-team behaviour-only `WORKER-POOL-SPEC.md` and verified
  on host under ThreadSanitizer (`tests/test_worker_pool_tsan.c`), while the
  kernel source itself (e.g. `hmx_prefill_dsp.c`'s `#define N_WORKERS 3U`)
  governs the actual worker thread count.

On-device cDSP verification (loader compatibility with/without
`DT_HEXAGON_VER` and `*_qaic_version`, `HAP_power_set` clock boost, VTCM/HMX
lock behaviour, and matched single-threaded vs 3-worker output hashes and
timings) is tracked in [PROVENANCE.md](PROVENANCE.md#open-clean-room--on-device-notes).

## Licence

MIT, see [LICENSE](LICENSE). Third-party notices for `quic/fastrpc`
(`BSD-3-Clause`) and `llvm-project` / `compiler-rt`
(`Apache-2.0 WITH LLVM-exception`) are in [NOTICE](NOTICE).

Hexagon and Snapdragon are trademarks of Qualcomm Incorporated; this project is
not affiliated with or endorsed by Qualcomm.
