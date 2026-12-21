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
documentation, compatible open-source code, and our own application wire
contracts. No Qualcomm Hexagon SDK files, headers, libraries, `qaic` outputs,
SDK-built `.so` binaries, or sign-in-gated documentation were consulted or
copied. See [PROVENANCE.md](PROVENANCE.md) for the complete source log and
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
│   ├── tf_qurt.h                # Clean-room single-threaded QuRT fallback header
│   ├── compat/                  # Optional forwarding shims (HAP_*.h, qurt_*.h)
│   ├── fastrpc/                 # BSD-3-Clause quic/fastrpc (AEEStdDef/Err, remote.h)
│   └── freestanding/            # Minimal C11 string.h, stdlib.h, sys/types.h
├── dispatcher/
│   ├── fastrpc_dispatch.h       # Overflow-safe FastRPC scalar/sequence unpack helpers
│   ├── hmx_prefill.spec.json    # Declarative wire-contract spec for hmx_prefill
│   ├── hmx_prefill.h            # Interface header for hmx_prefill
│   └── hmx_prefill_skel.c       # Hand-written FastRPC dispatcher (no qaic)
├── tests/
│   ├── run_host_tests.sh        # Host ASan+UBSan + freestanding Hexagon compile tests
│   ├── run_hexagon_link_tests.sh # Full Hexagon v81 link, ELF & HMX packet tests
│   ├── smoke_skel/              # Minimal self-contained HMX tile smoke skeleton
│   ├── test_dt_hexagon_ver.py   # Unit tests for post-link DT_HEXAGON_VER injection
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
- Zero unresolved `__hexagon*`, `qurt_*`, or `libm` symbols
- Zero `<unknown>` instructions in every compiled `.o` file and inside all `FUNC` symbols and `.plt`

### Opt-In `DT_HEXAGON_VER` Post-Link Tag

By default, `build.sh` emits a plain upstream `ld.lld` `.so` without a vendor
`DT_HEXAGON_VER` (`0x70000001`) dynamic tag. If on-device cDSP testing requires
`DT_HEXAGON_VER`, pass `--add-dt-hexagon-ver` (default value `3`, or
`--add-dt-hexagon-ver=<val>` for a custom unsigned 32-bit value):

```bash
./build.sh \
  --name hmx_prefill \
  --out /tmp/libhmx_prefill_skel.so \
  --compat-headers \
  --add-dt-hexagon-ver \
  --src /path/to/hmx_prefill_dsp.c \
  --src dispatcher/hmx_prefill_skel.c \
  -I /path/to/hmx_headers_dir
```

When enabled, `build.sh` passes `-Xlinker -T -Xlinker toolchain/dynamic-spare-slot.ld` (an
LLD `OVERWRITE_SECTIONS` fragment that reserves one extra 8-byte `DT_NULL` slot
inside `.dynamic` while preserving LLD's exact 4-PHDR layout) and runs
`toolchain/add-dt-hexagon-ver.py` to write `(0x70000001, version)` in-place with
zero section shifting or relocation patching. When omitted, neither step runs
and output is bit-for-bit plain upstream LLD.

## Running Tests

Host unit tests (ASan + UBSan at `-O0` and `-O2`, `-Wall -Wextra -Werror -Wpedantic`,
plus freestanding Hexagon v81 compile and symbol-binding checks):

```bash
HEXAGON_CLANG=$HOME/opt/hexagon-llvm/bin/clang \
LLVM_READELF=$HOME/opt/hexagon-llvm/bin/llvm-readelf \
./tests/run_host_tests.sh
```

End-to-end Hexagon v81 link, ELF invariant, and HMX VLIW packet-pairing tests
(optionally also builds and verifies TritSpeed's `libhmx_prefill_skel.so` when
`TRITSPEED_DIR` is provided):

```bash
NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm ./tests/run_hexagon_link_tests.sh
NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm TRITSPEED_DIR=/path/to/tritspeed-android ./tests/run_hexagon_link_tests.sh
```

## QuRT Single-Threaded Fallback & On-Device Status

Qualcomm's QuRT RTOS documentation (`80-VB419-178`) is behind a sign-in gate, so
under the clean-room rule `include/tf_qurt.h` implements a single-threaded
fallback (`qurt_thread_create()` returns `-1`, zero `qurt_*` imports). Kernels
that fall back to executing on the RPC thread when worker creation fails (such
as `hmx_prefill_dsp.c`) produce bit-identical numerical output without importing
any QuRT symbols.

First on-device cDSP verification (loading an upstream LLD `.so` without a
vendor `DT_HEXAGON_VER` tag, confirming `HAP_power_set` clock boost, VTCM/HMX
lock behaviour, and end-to-end logit hashes) is tracked as the next milestone;
see [PROVENANCE.md](PROVENANCE.md#open-clean-room--on-device-notes).

## Licence

MIT, see [LICENSE](LICENSE). Third-party notices for `quic/fastrpc`
(`BSD-3-Clause`) and `llvm-project` / `compiler-rt`
(`Apache-2.0 WITH LLVM-exception`) are in [NOTICE](NOTICE).

Hexagon and Snapdragon are trademarks of Qualcomm Incorporated; this project is
not affiliated with or endorsed by Qualcomm.
