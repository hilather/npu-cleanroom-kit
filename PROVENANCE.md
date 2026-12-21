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
| 1 | Upstream LLVM Project (`llvm`, `clang`, `lld`, `compiler-rt`) | `https://github.com/llvm/llvm-project.git` | `810d3e44e2c24561d4022fe09e1ec738edcd682c` (`2026-12-21T10:01:19Z`), pinned past `72a04b85b2` (PRs #222340, #240595, #243572, #246197, #248259, #251177) | `Apache-2.0 WITH LLVM-exception` | Hexagon v81 + HVX + HMX compiler, assembler, linker (`ld.lld`), Clang resource headers (`hexagon_types.h`, `hexagon_protos.h`, `hvx_hexagon_protos.h`, `hmx_hexagon_protos.h`), `compiler-rt/lib/builtins` (`libclang_rt.builtins-hexagon.a`), upstream MC test `llvm/test/MC/Hexagon/HexagonTestWriter/v68_hmx.s` (HMX syntax), `llvm/include/llvm/BinaryFormat/DynamicTags.def` (`DT_HEXAGON_VER = 0x70000001`), `llvm/tools/llvm-readobj/ELFDumper.cpp`, and `lld/ELF/` (`Arch/Hexagon.cpp`, `SyntheticSections.cpp`, `ScriptParser.cpp`, `LinkerScript.cpp` `OVERWRITE_SECTIONS` behaviour). |
| 2 | Qualcomm Innovation Center FastRPC | `https://github.com/quic/fastrpc` | `cee3789f0dad7238908acf3c6fded7d17a71ba6a` (checked 2026-12-21) | `BSD-3-Clause` | Verbatim copy of `inc/AEEStdDef.h`, `inc/AEEStdErr.h`, `inc/remote.h`, and `LICENSE.txt` into `include/fastrpc/`; `remote_arg` / `remote_buf` / `REMOTE_SCALARS_*` layout used to author `dispatcher/fastrpc_dispatch.h`; ELF structure of `test/v75/libcalculator_skel.so` inspected via `llvm-readelf` (facts only) to confirm `DT_HEXAGON_VER` tag `0x70000001` with default value `3`. |
| 3 | Public Qualcomm Hexagon SDK 6.7.0 Documentation | `https://docs.qualcomm.com/doc/80-77512-1/` | Published `2026-12-02` (opened signed out, 2026-12-21) | Public documentation (facts/API specs only; no text copied) | Public `HAP_power.h` and `HAP_compute_res.h` API reference pages used to author `include/tf_hap.h` from scratch (types, enum values, constants, weak runtime symbols, inline wrappers). |
| 4 | Public Qualcomm Hexagon V81 HMX Programmer's Reference Manual | `https://docs.qualcomm.com/doc/80-N2040-62/` | Public unauthenticated doc (cited by upstream LLVM PR #240595) | Public documentation (facts only) | HMX `.hf` accumulator/activation/weight memory instruction semantics and VLIW packet-pairing rules for `tests/smoke_skel/smoke_dsp.c` and disassembly verification. |
| 5 | ISO/IEC 9899:2011 (C11) & POSIX `<sys/types.h>` | C11 Sections 7.22 & 7.24 | Standard specification | Standard specification | Authored `include/freestanding/string.h`, `include/freestanding/stdlib.h`, and `include/freestanding/sys/types.h` from scratch with explicit `default` visibility for DSP runtime libc symbols. |
| 6 | TritSpeed Android (`hilather/tritspeed-android`, our own repo) | Branch `origin/neon/npu-reserve-release` / `origin/main`, files `engine/vulkan_m1/vk_hmx_bridge.c`, `engine/vulkan_m1/hmx/hmx_prefill.{idl,dsp.c}`, `engine/vulkan_m1/hmx/hmx_mit_kernels.h` | `f58a82f343a9852f36273d9c146f73b34f8a01fe` (tracked files via `git show` only) | `MIT` | Defines the FastRPC method numbers, scalar words, buffer layout implemented in `dispatcher/hmx_prefill.{h,spec.json,_skel.c}`, the worker-pool orchestration (`hvx_worker_entry`, `pool_start`, `pool_stop`, `pool_kick`, `pool_wait`), and provides the DSP kernel linked during clean-room verification. |
| 7 | Linux Kernel FastRPC Driver | `drivers/misc/fastrpc.c` | Public upstream kernel | `GPL-2.0` (**facts only, zero code copied**) | Consulted solely to confirm FastRPC scalar/buffer ordering semantics. |
| 8 | Two-Team Clean-Room Worker-Pool Behaviour Specification | `WORKER-POOL-SPEC.md` (two-team behaviour-only specification authored by the tester team for the clean-room implementer) | `2026-12-21` | Project-internal clean-room specification (behaviour & binary interface facts only; no copied vendor header, doc text, or decompiled code) | Sole source for the opt-in `NPU_KIT_WORKERS>0` mode in `include/tf_qurt.h` (exact 7 DSP runtime imports and 64-byte `qurt_thread_attr_t` stack-record layout), `tests/test_worker_pool_tsan.c` host `pthread` mock invariants, and the Section 5 opt-in load-compatibility flags (`--export-qaic-version` and `DT_HEXAGON_VER=3`). |

## Per-File Provenance Map

| Path | License | Provenance |
|---|---|---|
| `toolchain/LLVM_PIN.txt` | `MIT` | Authored from scratch; pins upstream `llvm-project` commit `810d3e44e2c24561d4022fe09e1ec738edcd682c`. |
| `toolchain/build-llvm.sh` | `MIT` | Authored from scratch from upstream LLVM & compiler-rt CMake build documentation. |
| `toolchain/flags.sh` | `MIT` | Authored from scratch for upstream Clang/LLD Hexagon v81 + HVX 128B + HMX flags. |
| `toolchain/dynamic-spare-slot.ld` | `MIT` | Authored from scratch using upstream LLD `OVERWRITE_SECTIONS` to reserve one spare 8-byte `DT_NULL` slot in `.dynamic`. |
| `toolchain/add-dt-hexagon-ver.py` | `MIT` | Authored from scratch (Python 3 stdlib only); injects `DT_HEXAGON_VER` (`0x70000001`, default `3`) into a pre-reserved spare `DT_NULL` slot in `PT_DYNAMIC`. |
| `build.sh` | `MIT` | Authored from scratch; invokes only upstream Clang, LLD, `llvm-readelf`, `llvm-objdump`, `libclang_rt.builtins-hexagon.a`, and (when `--add-dt-hexagon-ver` is opted in) `toolchain/add-dt-hexagon-ver.py`. |
| `include/fastrpc/AEEStdDef.h`, `AEEStdErr.h`, `remote.h`, `LICENSE.BSD-3-Clause.txt` | `BSD-3-Clause` | Vendored verbatim from `quic/fastrpc` (`cee3789f0dad7238908acf3c6fded7d17a71ba6a`). |
| `include/freestanding/string.h`, `stdlib.h`, `sys/types.h` | `MIT` | Authored from scratch from ISO C11 / POSIX specs with explicit `default` symbol visibility. |
| `include/tf_hap.h` | `MIT` | Authored from scratch from public `docs.qualcomm.com/doc/80-77512-1/` API docs (see exact URL table below), Hexagon ILP32/`-fshort-enums` ABI, and `include/fastrpc/`. |
| `include/tf_qurt.h` | `MIT` | Authored from scratch: default (`NPU_KIT_WORKERS=0`) clean-room single-threaded fallback; opt-in (`NPU_KIT_WORKERS>0`, e.g. `3`) clean-room 7-import QuRT worker-pool declarations and 64-byte stack attribute record builders authored solely from `WORKER-POOL-SPEC.md` (2026-12-21) and our own `hmx_prefill_dsp.c`. |
| `include/compat/*.h` | `MIT` | Authored from scratch; thin forwarding shims to `tf_hap.h` and `tf_qurt.h`. |
| `dispatcher/fastrpc_dispatch.h` | `MIT` | Authored from scratch from `include/fastrpc/remote.h` and overflow-safe LE marshaling rules. |
| `dispatcher/hmx_prefill.{h,spec.json,_skel.c}` | `MIT` | Authored from scratch from our own `tritspeed-android` `vk_hmx_bridge.c` & `hmx_prefill.idl` wire contract (no `qaic`), plus opt-in `NPU_KIT_EXPORT_QAIC_VERSION` (`<iface>_skel_invoke_qaic_version`) from `WORKER-POOL-SPEC.md` Section 5. |
| `tests/smoke_skel/*`, `tests/test_*.c`, `tests/test_worker_pool_tsan.c`, `tests/test_dt_hexagon_ver.py`, `tests/run_*.sh` | `MIT` | Authored from scratch for host ASan+UBSan and TSan+`pthread` worker-pool testing, `DT_HEXAGON_VER` post-link unit testing, and Hexagon v81 ELF/HMX link verification. |

## Public Unauthenticated Qualcomm Documentation URLs for `include/tf_hap.h`

All pages below are part of Qualcomm Hexagon SDK 6.7.0 public web documentation
(`80-77512-1`, published `2026-12-02`) and were verified `HTTP 200` without
cookies or account sign-in on `2026-12-21`:

### HAP Compute Resources (`crm_*` / `compute_resource_*` weak DSP symbols & `HAP_compute_res_*` inline wrappers)

| Symbols / Types | Public Signed-Out URL (`docs.qualcomm.com/doc/80-77512-1/`) |
|---|---|
| Complete `HAP_compute_res_*` inline wrapper definitions, `__attribute__((weak))` declarations for all 14 `crm_*` / `compute_resource_*` symbols, `HAP_COMPUTE_RES_API_VERSION` (`0x0300u`), `HAP_COMPUTE_RES_NOT_SUPPORTED` (`0x80000404`), and `compute_resource_attr_init_v2` → `compute_resource_attr_init` fallback | `https://docs.qualcomm.com/doc/80-77512-1/topic/HAP__compute__res_8h_source.html` (and raw topic markdown `https://docs.qualcomm.com/bundle/publicresource/80-77512-1/topics/HAP__compute__res_8h_source.md`) |
| `HAP_compute_res.h` overview & declarations | `https://docs.qualcomm.com/doc/80-77512-1/topic/HAP__compute__res_8h.html` |
| `HAP_compute_res_query_capability` → `crm_query_capability`; `HAP_COMPUTE_RES_PREEMPTION_CAPABILITY`, `HAP_COMPUTE_RES_AUTONOMOUS_PREEMPTION`, `HAP_COMPUTE_RES_HMX_LOCK4` | `https://docs.qualcomm.com/doc/80-77512-1/topic/group__Capability.html` |
| `HAP_compute_res_attr_init` → `compute_resource_attr_init_v2` / `compute_resource_attr_init`; `HAP_compute_res_attr_set_vtcm_param` → `compute_resource_attr_set_vtcm_param`; `HAP_compute_res_attr_set_hmx_param` → `compute_resource_attr_set_hmx_param`; `HAP_compute_res_attr_get_vtcm_ptr` → `compute_resource_attr_get_vtcm_ptr` | `https://docs.qualcomm.com/doc/80-77512-1/topic/group__attributes.html` |
| `HAP_compute_res_acquire` → `compute_resource_acquire`; `HAP_compute_res_release` → `compute_resource_release` | `https://docs.qualcomm.com/doc/80-77512-1/topic/group__acquire__release.html` |
| `HAP_compute_res_hmx_lock4`/`unlock4` → `crm_hmx_lock4`/`crm_hmx_unlock4`; `HAP_compute_res_hmx_lock3`/`unlock3` → `crm_hmx_lock3`/`crm_hmx_unlock3`; `HAP_compute_res_hmx_lock`/`unlock` → `compute_resource_hmx_lock`/`compute_resource_hmx_unlock`; `HAP_COMPUTE_RES_HMX_NON_SHARED` | `https://docs.qualcomm.com/doc/80-77512-1/topic/group__HMX.html` |
| `compute_res_attr_t` (`unsigned long long attributes[20]`, 160 B, align 8) | `https://docs.qualcomm.com/doc/80-77512-1/topic/structcompute__res__attr__t.html` |
| `compute_res_hmx_mutex_t` (`void *mutex`, `void (*lock)(void *)`, `void (*unlock)(void *)`, 12 B on ILP32) | `https://docs.qualcomm.com/doc/80-77512-1/topic/structcompute__res__hmx__mutex__t.html` |

### HAP Power (`HAP_power_set`, `HAP_power_request_t`, DCVS v3 / HVX / HMX)

| Symbols / Types | Public Signed-Out URL (`docs.qualcomm.com/doc/80-77512-1/`) |
|---|---|
| Complete `HAP_power.h` enums, structs, union members, and `HAP_power_set` declaration | `https://docs.qualcomm.com/doc/80-77512-1/topic/HAP__power_8h_source.html` |
| `HAP_power_set` API reference | `https://docs.qualcomm.com/doc/80-77512-1/topic/group__HAP__power__functions.html` |
| `HAP_Power_request_type`, `HAP_power_dcvs_v2_payload_option`, `HAP_dcvs_voltage_corner_t` | `https://docs.qualcomm.com/doc/80-77512-1/topic/group__HAP__power__enums.html` |
| `HAP_power_request_t` (120 B, align 8, union at offset `+8`) | `https://docs.qualcomm.com/doc/80-77512-1/topic/structHAP__power__request__t.html` |
| `HAP_power_dcvs_v3_payload` (80 B, align 4) | `https://docs.qualcomm.com/doc/80-77512-1/topic/structHAP__power__dcvs__v3__payload.html` |

## Open Clean-Room & On-Device Notes

### 1. QuRT (`include/tf_qurt.h`) — Default Single-Threaded Fallback & Opt-In 3-Worker Pool
Qualcomm's *Hexagon QuRT RTOS User Guide* (`80-VB419-178`) requires Qualcomm
account sign-in (`HTTP 302` redirect to `account.qualcomm.com`, `"isPublic": false`),
and the public Hexagon SDK 6.7.0 web documentation (`80-77512-1`) contains no
public QuRT ABI reference. Under the clean-room rule, no gated QuRT
documentation or SDK headers were ever consulted.

`include/tf_qurt.h` supports two modes controlled by `NPU_KIT_WORKERS`:
- **Default (`NPU_KIT_WORKERS=0` or unset):** clean-room single-threaded
  fallback (`TF_QURT_SINGLE_THREADED == 1`). `qurt_thread_create()` returns
  `-1` (no worker threads spawned), zero `qurt_*` dynamic symbols are imported,
  and kernels such as `hmx_prefill_dsp.c` execute directly on the RPC thread
  with bit-identical numerical results.
- **Opt-in worker pool (`NPU_KIT_WORKERS=3`, via `build.sh --workers 3`):**
  implemented strictly from the two-team behaviour-only specification
  `WORKER-POOL-SPEC.md` (2026-12-21) and our own `hmx_prefill_dsp.c`:
  - `qurt_thread_attr_t` is a 64-byte, 8-byte-aligned stack record populated by
    inline byte/word stores (zero `qurt_thread_attr_*` imports, zero `memset`
    calls in `qurt_thread_attr_init`).
  - Only the exact 7 Section 2 DSP runtime symbols are declared with explicit
    `default` visibility: `qurt_thread_get_id`, `qurt_thread_get_priority`,
    `qurt_thread_create`, `qurt_thread_join`, `qurt_futex_wait`,
    `qurt_futex_wake`, and `qurt_hvx_unlock`.
  - Verified on host under ThreadSanitizer (`tests/test_worker_pool_tsan.c`)
    and kept opt-in behind `NPU_KIT_WORKERS=3` (default `0`) until on-device
    verification confirms bit-identical output and speedup.

### 2. Load-Compatibility Flags (`--add-dt-hexagon-ver` and `--export-qaic-version`)
Upstream `ld.lld` emits standard ELF32 little-endian Hexagon shared objects
(`EF_HEXAGON_MACH_V81 = 0x81`, `DT_SONAME`, SysV `DT_HASH`, `DF_SYMBOLIC`,
zero `DT_NEEDED`, zero `DT_GNU_HASH`, `R_HEX_GLOB_DAT`/`R_HEX_JMP_SLOT`),
exporting `<iface>_skel_invoke` without vendor-specific tags or extra version
symbols.

Per `WORKER-POOL-SPEC.md` Section 5, two independent opt-in flags (both **OFF**
by default) are prepared for on-device cDSP loader compatibility testing:
1. `--add-dt-hexagon-ver[=<val>]` (default value `3`): reserves one spare
   8-byte `DT_NULL` slot via `toolchain/dynamic-spare-slot.ld` and writes
   `DT_HEXAGON_VER` (`0x70000001`) in-place via `toolchain/add-dt-hexagon-ver.py`.
2. `--export-qaic-version[=<val>]` (default value `0`): defines
   `-DNPU_KIT_EXPORT_QAIC_VERSION=1 -DNPU_KIT_QAIC_VERSION=<val>U` to export
   `uint32_t <iface>_skel_invoke_qaic_version` (`OBJECT GLOBAL DEFAULT`, size 4).

The following runtime behaviours are explicitly marked for on-device
verification:
1. Confirming whether the cDSP unsigned-PD loader accepts an upstream LLD `.so`
   without `DT_HEXAGON_VER` or `<iface>_skel_invoke_qaic_version` (and testing
   `--add-dt-hexagon-ver` / `--export-qaic-version` if required).
2. Confirming `HAP_power_set` returns `0` and raises cDSP clocks (validating
   `HAP_power_request_t` layout against observed timing).
3. Confirming `HAP_compute_res_acquire` returns a valid VTCM pointer and HMX
   lock-path selection (`LOCK_4` / `LOCK_3` / legacy) matches device capability.
4. Confirming bit-identical FP16 output / logit hashes across single-threaded
   (`--workers 0`) and 3-worker (`--workers 3`) builds.

### 3. LLD Hexagon Inter-Section `.text` Padding
Upstream `lld/ELF/Arch/Hexagon.cpp` does not override `trapInstr`, so LLD
zero-fills 4–12 byte alignment gaps between separate `.o` input `.text` sections
with `0x00000000` (which `llvm-objdump` prints as `<unknown>` strictly outside
function bounds). `build.sh` verifies zero `<unknown>` instructions in every
compiled `.o` file and zero `<unknown>` instructions inside any `FUNC` symbol
or `.plt` (and zero non-zero `<unknown>` encodings anywhere) in the linked `.so`.
