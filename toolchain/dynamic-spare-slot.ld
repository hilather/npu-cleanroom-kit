/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * LLD OVERWRITE_SECTIONS linker script fragment that reserves one spare
 * 8-byte Elf32_Dyn DT_NULL slot (0, 0) at the end of .dynamic without
 * enabling full custom-script mode (preserving LLD's default 4-PHDR layout:
 * PHDR, R E LOAD @ 0x1000, RW LOAD @ 0x1000, and DYNAMIC).
 *
 * Used by build.sh when --add-dt-hexagon-ver is enabled so
 * toolchain/add-dt-hexagon-ver.py can inject (DT_HEXAGON_VER, version)
 * into the first trailing DT_NULL slot in-place while leaving a valid
 * trailing DT_NULL terminator, with zero section shifting or relocation
 * rewriting.
 */

OVERWRITE_SECTIONS {
  .dynamic : {
    *(.dynamic)
    LONG(0);
    LONG(0);
  }
}
