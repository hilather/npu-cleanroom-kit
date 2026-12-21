# Clean-Room Provenance Log

This document records the exact public sources consulted to create
`npu-cleanroom-kit` and confirms compliance with the project's clean-room rule.

## Clean-Room Rule

No Qualcomm Hexagon SDK files, headers, libraries, `qaic` outputs, SDK-built
shared objects, SDK disassemblies, or documentation behind a Qualcomm account
sign-in were opened, read, copied, or consulted by any implementer of this
repository.

## External Public Sources Consulted

| # | Source | Location / Identifier | Commit / Date | License | How Used |
|---|---|---|---|---|---|
| 1 | Upstream LLVM Project (`llvm`, `clang`, `lld`, `compiler-rt`) | `https://github.com/llvm/llvm-project.git` | `810d3e44e2c24561d4022fe09e1ec738edcd682c` (`2026-12-21T10:01:19Z`), pinned past `72a04b85b2` (PRs #222340, #240595, #243572, #246197, #248259, #251177) | `Apache-2.0 WITH LLVM-exception` | Hexagon v81 + HVX + HMX compiler, assembler, linker (`ld.lld`), Clang resource headers (`hexagon_types.h`, `hexagon_protos.h`, `hvx_hexagon_protos.h`, `hmx_hexagon_protos.h`), `compiler-rt/lib/builtins` (`libclang_rt.builtins-hexagon.a`), upstream MC test `llvm/test/MC/Hexagon/HexagonTestWriter/v68_hmx.s` (HMX syntax), and `lld/ELF/Arch/Hexagon.cpp` (Hexagon ELF ABI/padding facts). |
| 2 | Qualcomm Innovation Center FastRPC | `https://github.com/quic/fastrpc` | `cee3789f0dad7238908acf3c6fded7d17a71ba6a` (checked 2026-12-21) | `BSD-3-Clause` | Verbatim copy of `inc/AEEStdDef.h`, `inc/AEEStdErr.h`, `inc/remote.h`, and `LICENSE.txt` into `include/fastrpc/`; `remote_arg` / `remote_buf` / `REMOTE_SCALARS_*` layout used to author `dispatcher/fastrpc_dispatch.h`. |
| 3 | Public Qualcomm Hexagon SDK 6.7.0 Documentation | `https://docs.qualcomm.com/doc/80-77512-1/` | Published `2026-12-02` (opened signed out, 2026-12-21) | Public documentation (facts/API specs only; no text copied) | Public `HAP_power.h` and `HAP_compute_res.h` API reference pages used to author `include/tf_hap.h` from scratch (types, enum values, constants, weak runtime symbols, inline wrappers). |
| 4 | Public Qualcomm Hexagon V81 HMX Programmer's Reference Manual | `https://docs.qualcomm.com/doc/80-N2040-62/` | Public unauthenticated doc (cited by upstream LLVM PR #240595) | Public documentation (facts only) | HMX `.hf` accumulator/activation/weight memory instruction semantics and VLIW packet-pairing rules for `tests/smoke_skel/smoke_dsp.c` and disassembly verification. |
| 5 | ISO/IEC 9899:2011 (C11) & POSIX `<sys/types.h>` | C11 Sections 7.22 & 7.24 | Standard specification | Standard specification | Authored `include/freestanding/string.h`, `include/freestanding/stdlib.h`, and `include/freestanding/sys/types.h` from scratch with explicit `default` visibility for DSP runtime libc symbols. |
| 6 | TritSpeed Android (`hilather/tritspeed-android`, our own repo) | Branch `origin/neon/npu-reserve-release`, files `engine/vulkan_m1/vk_hmx_bridge.c`, `engine/vulkan_m1/hmx/hmx_prefill.{idl,dsp.c}`, `engine/vulkan_m1/hmx/hmx_mit_kernels.h` | `f58a82f343a9852f36273d9c146f73b34f8a01fe` (tracked files via `git show` only) | `MIT` | Defines the FastRPC method numbers, scalar words, and buffer layout implemented in `dispatcher/hmx_prefill.{h,spec.json,_skel.c}`, and provides the DSP kernel linked during clean-room verification. |
| 7 | Linux Kernel FastRPC Driver | `drivers/misc/fastrpc.c` | Public upstream kernel | `GPL-2.0` (**facts only, zero code copied**) | Consulted solely to confirm FastRPC scalar/buffer ordering semantics. |

## Per-File Provenance Map

| Path | License | Provenance |
|---|---|---|
| `toolchain/LLVM_PIN.txt` | `MIT` | Authored from scratch; pins upstream `llvm-project` commit `810d3e44e2c24561d4022fe09e1ec738edcd682c`. |
| `toolchain/build-llvm.sh` | `MIT` | Authored from scratch from upstream LLVM & compiler-rt CMake build documentation. |
| `toolchain/flags.sh` | `MIT` | Authored from scratch for upstream Clang/LLD Hexagon v81 + HVX 128B + HMX flags. |
| `build.sh` | `MIT` | Authored from scratch; invokes only upstream Clang, LLD, `llvm-readelf`, `llvm-objdump`, and `libclang_rt.builtins-hexagon.a`. |
| `include/fastrpc/AEEStdDef.h`, `AEEStdErr.h`, `remote.h`, `LICENSE.BSD-3-Clause.txt` | `BSD-3-Clause` | Vendored verbatim from `quic/fastrpc` (`cee3789f0dad7238908acf3c6fded7d17a71ba6a`). |
| `include/freestanding/string.h`, `stdlib.h`, `sys/types.h` | `MIT` | Authored from scratch from ISO C11 / POSIX specs with explicit `default` symbol visibility. |
| `include/tf_hap.h` | `MIT` | Authored from scratch from public `docs.qualcomm.com/doc/80-77512-1/` API docs, Hexagon ILP32/`-fshort-enums` ABI, and `include/fastrpc/`. |
| `include/tf_qurt.h` | `MIT` | Authored from scratch as a clean-room single-threaded fallback (see QuRT note below). |
| `include/compat/*.h` | `MIT` | Authored from scratch; thin forwarding shims to `tf_hap.h` and `tf_qurt.h`. |
| `dispatcher/fastrpc_dispatch.h` | `MIT` | Authored from scratch from `include/fastrpc/remote.h` and overflow-safe LE marshaling rules. |
| `dispatcher/hmx_prefill.{h,spec.json,_skel.c}` | `MIT` | Authored from scratch from our own `tritspeed-android` `vk_hmx_bridge.c` & `hmx_prefill.idl` wire contract (no `qaic`). |
| `tests/smoke_skel/*`, `tests/test_*.c`, `tests/run_*.sh` | `MIT` | Authored from scratch for host ASan+UBSan unit testing and Hexagon v81 ELF/HMX link verification. |

## Open Clean-Room & On-Device Notes

### 1. QuRT (`include/tf_qurt.h`) — Single-Threaded Clean-Room Fallback
Qualcomm's *Hexagon QuRT RTOS User Guide* (`80-VB419-178`) requires Qualcomm
account sign-in (`HTTP 302` redirect to `account.qualcomm.com`, `"isPublic": false`),
and the public Hexagon SDK 6.7.0 web documentation (`80-77512-1`) contains no
public QuRT ABI reference (no `qurt_thread_attr_t` struct layout or linkage
specification). Furthermore, `worker_pool` is an SDK-pushed library rather than
a DSP firmware export.

Per the clean-room rule, we neither consulted gated QuRT documentation nor
guessed QuRT ABI layouts. Instead, `include/tf_qurt.h` provides a clean-room
single-threaded fallback:
- `qurt_thread_create()` returns `-1` (no worker threads spawned), causing
  kernels with a worker-pool fallback (such as `hmx_prefill_dsp.c`) to run
  dequantization and interleaving directly on the RPC thread with bit-identical
  numerical results.
- Zero `qurt_*` dynamic symbols are imported by the resulting skeleton `.so`.

### 2. `DT_HEXAGON_VER` and First On-Device Verification
Upstream `ld.lld` emits standard ELF32 little-endian Hexagon shared objects
(`EF_HEXAGON_MACH_V81 = 0x81`, `DT_SONAME`, SysV `DT_HASH`, `DF_SYMBOLIC`,
zero `DT_NEEDED`, zero `DT_GNU_HASH`, `R_HEX_GLOB_DAT`/`R_HEX_JMP_SLOT`),
without a vendor-specific `DT_HEXAGON_VER` dynamic tag.

The following runtime behaviours are explicitly marked for first on-device
verification (Step 5 of the verification plan):
1. Confirming the cDSP unsigned-PD loader accepts an upstream LLD `.so` without
   `DT_HEXAGON_VER`.
2. Confirming `HAP_power_set` returns `0` and raises cDSP clocks (validating
   `HAP_power_request_t` layout against observed timing).
3. Confirming `HAP_compute_res_acquire` returns a valid VTCM pointer and HMX
   lock-path selection (`LOCK_4` / `LOCK_3` / legacy) matches device capability.
4. Confirming bit-identical FP16 output / logit hashes against the baseline.

### 3. LLD Hexagon Inter-Section `.text` Padding
Upstream `lld/ELF/Arch/Hexagon.cpp` does not override `trapInstr`, so LLD
zero-fills 4–12 byte alignment gaps between separate `.o` input `.text` sections
with `0x00000000` (which `llvm-objdump` prints as `<unknown>` strictly outside
function bounds). `build.sh` verifies zero `<unknown>` instructions in every
compiled `.o` file and zero `<unknown>` instructions inside any `FUNC` symbol
or `.plt` (and zero non-zero `<unknown>` encodings anywhere) in the linked `.so`.
