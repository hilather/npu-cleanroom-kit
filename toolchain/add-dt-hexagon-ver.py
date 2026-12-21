#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
"""
Inject DT_HEXAGON_VER (0x70000001) into an ELF32 little-endian Hexagon
shared object (.so) in-place using a pre-reserved spare DT_NULL slot inside
PT_DYNAMIC / .dynamic (zero section shifting, zero relocation patching).

Usage:
  add-dt-hexagon-ver.py [--version 3] [--allow-replace] <input.so> [-o <output.so>]

Clean-room provenance:
  - DT_HEXAGON_VER = 0x70000001: upstream LLVM
    llvm/include/llvm/BinaryFormat/DynamicTags.def (Apache-2.0 WITH LLVM-exception).
  - Default value 3: observed in public quic/fastrpc
    test/v75/libcalculator_skel.so (BSD-3-Clause).
"""

import argparse
import os
import re
import stat
import struct
import sys
import tempfile

ELF_MAGIC = b"\x7fELF"
ELFCLASS32 = 1
ELFDATA2LSB = 1
EV_CURRENT = 1
ET_DYN = 3
EM_HEXAGON = 164

ELF32_EHDR_SIZE = 52
ELF32_PHDR_SIZE = 32
ELF32_SHDR_SIZE = 40
ELF32_DYN_SIZE = 8
PN_XNUM = 0xFFFF

PT_DYNAMIC = 2
SHT_DYNAMIC = 6

DT_NULL = 0
DT_HEXAGON_VER = 0x70000001
DEFAULT_HEXAGON_VER = 3
UINT32_MAX = 0xFFFFFFFF

_VERSION_RE = re.compile(r"^(0[xX][0-9a-fA-F]+|[0-9]+)$")


class ElfError(ValueError):
    """Raised when the input binary violates ELF32 Hexagon invariants."""


def parse_version(raw: str) -> int:
    """Parse an unsigned 32-bit version >= 1 (strict decimal or 0x... hex)."""
    text = raw.strip()
    if not text:
        raise argparse.ArgumentTypeError("version must not be empty")
    if not _VERSION_RE.match(text):
        raise argparse.ArgumentTypeError(
            f"invalid version '{raw}': expected decimal or 0x-prefixed hex integer"
        )
    base = 16 if text.startswith(("0x", "0X")) else 10
    value = int(text, base)
    if value < 1 or value > UINT32_MAX:
        raise argparse.ArgumentTypeError(
            f"version must be in range 1..0x{UINT32_MAX:x}, got {raw!r} ({value})"
        )
    return value


def inject_dt_hexagon_ver(
    data: bytes,
    version: int = DEFAULT_HEXAGON_VER,
    allow_replace: bool = False,
) -> bytes:
    """Validate an ELF32 LE ET_DYN EM_HEXAGON image and inject DT_HEXAGON_VER."""
    if not isinstance(version, int) or isinstance(version, bool) or version < 1 or version > UINT32_MAX:
        raise ElfError(f"version must be an unsigned 32-bit integer >= 1, got {version!r}")

    size = len(data)
    if size < ELF32_EHDR_SIZE:
        raise ElfError(f"file too small for ELF32 header ({size} < {ELF32_EHDR_SIZE} bytes)")

    if data[:4] != ELF_MAGIC:
        raise ElfError("not an ELF file (missing 0x7f 'E' 'L' 'F' magic)")

    ei_class, ei_data, ei_version = data[4], data[5], data[6]
    if ei_class != ELFCLASS32:
        raise ElfError(f"unsupported ELF class {ei_class} (expected ELFCLASS32 = {ELFCLASS32})")
    if ei_data != ELFDATA2LSB:
        raise ElfError(f"unsupported ELF endianness {ei_data} (expected ELFDATA2LSB = {ELFDATA2LSB})")
    if ei_version != EV_CURRENT:
        raise ElfError(f"unsupported ELF ident version {ei_version} (expected {EV_CURRENT})")

    (
        e_type,
        e_machine,
        e_version,
        _e_entry,
        e_phoff,
        e_shoff,
        _e_flags,
        e_ehsize,
        e_phentsize,
        e_phnum,
        e_shentsize,
        e_shnum,
        _e_shstrndx,
    ) = struct.unpack_from("<HHIIIIIHHHHHH", data, 16)

    if e_type != ET_DYN:
        raise ElfError(f"unsupported ELF type {e_type} (expected ET_DYN = {ET_DYN})")
    if e_machine != EM_HEXAGON:
        raise ElfError(f"unsupported ELF machine {e_machine} (expected EM_HEXAGON = {EM_HEXAGON})")
    if e_version != EV_CURRENT:
        raise ElfError(f"unsupported ELF header version {e_version} (expected {EV_CURRENT})")
    if e_ehsize != ELF32_EHDR_SIZE:
        raise ElfError(f"unexpected ELF32 header size {e_ehsize} (expected {ELF32_EHDR_SIZE})")
    if e_phnum == PN_XNUM:
        raise ElfError(
            f"extended program header count PN_XNUM (0x{PN_XNUM:x}) is not supported"
        )
    if e_phnum == 0 or e_phoff == 0:
        raise ElfError("ELF has no program headers")
    if e_phentsize != ELF32_PHDR_SIZE:
        raise ElfError(f"unexpected Elf32_Phdr size {e_phentsize} (expected {ELF32_PHDR_SIZE})")

    ph_end = e_phoff + e_phnum * e_phentsize
    if ph_end > size:
        raise ElfError(
            f"program header table exceeds file size (end=0x{ph_end:x} > size=0x{size:x})"
        )

    dyn_phdrs = []
    for idx in range(e_phnum):
        ph_off = e_phoff + idx * e_phentsize
        p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align = (
            struct.unpack_from("<8I", data, ph_off)
        )
        if p_type == PT_DYNAMIC:
            dyn_phdrs.append((p_offset, p_vaddr, p_filesz, p_memsz, p_flags, p_align))

    if len(dyn_phdrs) == 0:
        raise ElfError("ELF has no PT_DYNAMIC program header")
    if len(dyn_phdrs) > 1:
        raise ElfError(f"ELF has {len(dyn_phdrs)} PT_DYNAMIC program headers (expected 1)")

    dyn_off, dyn_vaddr, dyn_filesz, dyn_memsz, _dyn_flags, _dyn_align = dyn_phdrs[0]
    if dyn_off < ELF32_EHDR_SIZE:
        raise ElfError(
            f"PT_DYNAMIC offset 0x{dyn_off:x} overlaps ELF32 header (< 0x{ELF32_EHDR_SIZE:x})"
        )
    if dyn_filesz != dyn_memsz:
        raise ElfError(
            f"PT_DYNAMIC FileSiz (0x{dyn_filesz:x}) != MemSiz (0x{dyn_memsz:x})"
        )
    if dyn_filesz < ELF32_DYN_SIZE or (dyn_filesz % ELF32_DYN_SIZE) != 0:
        raise ElfError(
            f"PT_DYNAMIC size 0x{dyn_filesz:x} is not a positive multiple of {ELF32_DYN_SIZE}"
        )
    if dyn_off + dyn_filesz > size:
        raise ElfError(
            f"PT_DYNAMIC range [0x{dyn_off:x}, 0x{dyn_off + dyn_filesz:x}) exceeds file size 0x{size:x}"
        )

    if (e_shoff == 0) != (e_shnum == 0):
        raise ElfError(
            f"inconsistent section header table fields (e_shoff=0x{e_shoff:x}, e_shnum={e_shnum})"
        )

    # Cross-check SHT_DYNAMIC section header when a section header table is present.
    if e_shoff != 0 and e_shnum > 0:
        if e_shentsize != ELF32_SHDR_SIZE:
            raise ElfError(
                f"unexpected Elf32_Shdr size {e_shentsize} (expected {ELF32_SHDR_SIZE})"
            )
        sh_end = e_shoff + e_shnum * e_shentsize
        if sh_end > size:
            raise ElfError(
                f"section header table exceeds file size (end=0x{sh_end:x} > size=0x{size:x})"
            )
        sht_dyn = []
        for idx in range(e_shnum):
            sh_off_hdr = e_shoff + idx * e_shentsize
            (
                _sh_name,
                sh_type,
                _sh_flags,
                sh_addr,
                sh_offset,
                sh_size,
                _sh_link,
                _sh_info,
                _sh_addralign,
                sh_entsize,
            ) = struct.unpack_from("<10I", data, sh_off_hdr)
            if sh_type == SHT_DYNAMIC:
                sht_dyn.append((sh_addr, sh_offset, sh_size, sh_entsize))
        if len(sht_dyn) > 1:
            raise ElfError(f"ELF has {len(sht_dyn)} SHT_DYNAMIC sections (expected <= 1)")
        if len(sht_dyn) == 1:
            sh_addr, sh_offset, sh_size, sh_entsize = sht_dyn[0]
            if sh_addr != dyn_vaddr or sh_offset != dyn_off or sh_size != dyn_filesz:
                raise ElfError(
                    f"SHT_DYNAMIC (addr=0x{sh_addr:x}, off=0x{sh_offset:x}, size=0x{sh_size:x}) "
                    f"does not match PT_DYNAMIC (vaddr=0x{dyn_vaddr:x}, off=0x{dyn_off:x}, "
                    f"size=0x{dyn_filesz:x})"
                )
            if sh_entsize not in (0, ELF32_DYN_SIZE):
                raise ElfError(
                    f"SHT_DYNAMIC sh_entsize {sh_entsize} != {ELF32_DYN_SIZE}"
                )

    num_entries = dyn_filesz // ELF32_DYN_SIZE
    entries = [
        struct.unpack_from("<II", data, dyn_off + i * ELF32_DYN_SIZE)
        for i in range(num_entries)
    ]

    first_null_idx = None
    existing_ver_indices = []
    for idx, (d_tag, _d_val) in enumerate(entries):
        if d_tag == DT_NULL:
            first_null_idx = idx
            break
        if d_tag == DT_HEXAGON_VER:
            existing_ver_indices.append(idx)

    if first_null_idx is None:
        raise ElfError("PT_DYNAMIC is not terminated by DT_NULL")

    if len(existing_ver_indices) > 1:
        raise ElfError(
            f"PT_DYNAMIC contains duplicate DT_HEXAGON_VER (0x{DT_HEXAGON_VER:x}) entries"
        )

    # Verify all trailing entries from first_null_idx onward are clean (0, 0) DT_NULLs
    # (checked before --allow-replace as well so malformed tables are always rejected).
    trailing = entries[first_null_idx:]
    for offset_idx, (d_tag, d_val) in enumerate(trailing):
        if d_tag != DT_NULL or d_val != 0:
            raise ElfError(
                f"non-zero dynamic entry (0x{d_tag:x}, 0x{d_val:x}) at index "
                f"{first_null_idx + offset_idx} after DT_NULL"
            )

    out = bytearray(data)

    if len(existing_ver_indices) == 1:
        ver_idx = existing_ver_indices[0]
        existing_val = entries[ver_idx][1]
        if not allow_replace:
            raise ElfError(
                f"DT_HEXAGON_VER (0x{DT_HEXAGON_VER:x}) already present with value "
                f"{existing_val} (0x{existing_val:x}); pass --allow-replace to overwrite"
            )
        struct.pack_into(
            "<II", out, dyn_off + ver_idx * ELF32_DYN_SIZE, DT_HEXAGON_VER, version
        )
        return bytes(out)

    # Require at least two consecutive (0, 0) entries so one remains as terminator.
    if len(trailing) < 2:
        raise ElfError(
            "PT_DYNAMIC has no spare DT_NULL slot (found only 1 trailing DT_NULL); "
            "link with -Xlinker -T -Xlinker toolchain/dynamic-spare-slot.ld to reserve a spare slot"
        )

    struct.pack_into(
        "<II", out, dyn_off + first_null_idx * ELF32_DYN_SIZE, DT_HEXAGON_VER, version
    )
    return bytes(out)


def write_atomic(dest_path: str, content: bytes, mode: int) -> None:
    """Atomically write content to dest_path via temporary file + os.replace."""
    dest_abs = os.path.abspath(dest_path)
    dest_dir = os.path.dirname(dest_abs)
    if not os.path.isdir(dest_dir):
        raise FileNotFoundError(f"output directory does not exist: {dest_dir}")

    safe_mode = stat.S_IMODE(mode) & 0o777
    tmp_path = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=dest_dir,
            prefix=".add-dt-hexagon-ver-",
            suffix=".tmp",
            delete=False,
        ) as tmp:
            tmp_path = tmp.name
            tmp.write(content)
            tmp.flush()
            os.fsync(tmp.fileno())
        os.chmod(tmp_path, safe_mode)
        os.replace(tmp_path, dest_abs)
        tmp_path = None
    finally:
        if tmp_path is not None and os.path.exists(tmp_path):
            try:
                os.unlink(tmp_path)
            except OSError:
                pass


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Inject DT_HEXAGON_VER (0x70000001) into an ELF32 LE Hexagon shared "
            "object (.so) using a pre-reserved spare DT_NULL slot in PT_DYNAMIC."
        )
    )
    parser.add_argument(
        "--version",
        type=parse_version,
        default=DEFAULT_HEXAGON_VER,
        help=(
            f"Unsigned 32-bit DT_HEXAGON_VER value >= 1 (decimal or 0x... hex; "
            f"default: {DEFAULT_HEXAGON_VER})"
        ),
    )
    parser.add_argument(
        "--allow-replace",
        action="store_true",
        help="Overwrite an existing DT_HEXAGON_VER tag in-place instead of failing",
    )
    parser.add_argument(
        "input",
        metavar="INPUT_SO",
        help="Input ELF32 Hexagon shared library (.so)",
    )
    parser.add_argument(
        "-o",
        "--output",
        metavar="OUTPUT_SO",
        default=None,
        help="Output path (default: atomically overwrite INPUT_SO in-place, resolving symlinks)",
    )
    return parser


def main(argv=None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    try:
        in_stat = os.stat(args.input)
        with open(args.input, "rb") as f:
            raw = f.read()
        patched = inject_dt_hexagon_ver(
            raw,
            version=args.version,
            allow_replace=args.allow_replace,
        )
        dest = args.output if args.output is not None else os.path.realpath(args.input)
        write_atomic(dest, patched, stat.S_IMODE(in_stat.st_mode) & 0o777)
    except (OSError, ElfError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
