#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
"""
Host unit tests for toolchain/add-dt-hexagon-ver.py.

Tests synthetic ELF32 Hexagon images (happy path, custom versions, duplicate
tag handling, missing spare DT_NULL rejection, malformed/non-Hexagon/ELF64/BE/
ET_EXEC/truncated ELF rejection, atomic -o and in-place writes) plus real
Hexagon ld.lld output when the upstream Hexagon LLVM toolchain is available.
"""

import importlib.util
import os
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT_PATH = os.path.join(REPO_ROOT, "toolchain", "add-dt-hexagon-ver.py")
SPARE_LD_PATH = os.path.join(REPO_ROOT, "toolchain", "dynamic-spare-slot.ld")

SPEC = importlib.util.spec_from_file_location("add_dt_hexagon_ver", SCRIPT_PATH)
MOD = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
_prev_dont_write_bytecode = sys.dont_write_bytecode
sys.dont_write_bytecode = True
try:
    SPEC.loader.exec_module(MOD)
finally:
    sys.dont_write_bytecode = _prev_dont_write_bytecode


def make_synthetic_elf(
    dyn_entries,
    *,
    ei_class=1,
    ei_data=1,
    ei_version=1,
    e_type=3,
    e_machine=164,
    e_version=1,
    include_pt_dynamic=True,
    extra_pt_dynamic=False,
    dyn_off_override=None,
    dyn_memsz_override=None,
    dyn_filesz_override=None,
    e_phentsize_override=None,
    e_phnum_override=None,
    include_shdr=True,
    e_shentsize_override=None,
    e_shoff_override=None,
    e_shnum_override=None,
    sh_dyn_addr_override=None,
    sh_dyn_size_override=None,
    sh_dyn_off_override=None,
    sh_entsize_override=None,
    truncate_to=None,
):
    """Build a minimal valid ELF32 LE Hexagon DYN binary in memory."""
    ehdr_size = 52
    phdr_size = 32
    shdr_size = 40

    phdrs = []
    dyn_off = 0x100
    pt_dyn_off = dyn_off if dyn_off_override is None else dyn_off_override
    dyn_bytes = b"".join(struct.pack("<II", tag, val) for tag, val in dyn_entries)
    dyn_filesz = len(dyn_bytes) if dyn_filesz_override is None else dyn_filesz_override
    dyn_memsz = dyn_filesz if dyn_memsz_override is None else dyn_memsz_override

    if include_pt_dynamic:
        phdrs.append(
            struct.pack(
                "<8I",
                2,           # PT_DYNAMIC
                pt_dyn_off,  # p_offset
                pt_dyn_off,  # p_vaddr
                pt_dyn_off,  # p_paddr
                dyn_filesz,  # p_filesz
                dyn_memsz,   # p_memsz
                6,           # PF_R | PF_W
                4,           # p_align
            )
        )
    if extra_pt_dynamic:
        phdrs.append(phdrs[0])

    # Always include at least one PT_LOAD so e_phnum > 0 even when testing missing PT_DYNAMIC
    phdrs.insert(
        0,
        struct.pack(
            "<8I",
            1,                       # PT_LOAD
            0,                       # p_offset
            0,                       # p_vaddr
            0,                       # p_paddr
            dyn_off + len(dyn_bytes),
            dyn_off + len(dyn_bytes),
            6,                       # PF_R | PF_W
            0x1000,                  # p_align
        ),
    )

    ph_off = ehdr_size
    ph_bytes = b"".join(phdrs)
    assert ph_off + len(ph_bytes) <= dyn_off

    body = bytearray(dyn_off)
    body[ph_off : ph_off + len(ph_bytes)] = ph_bytes
    body.extend(dyn_bytes)

    if include_shdr:
        # Align section header table to 4 bytes
        while len(body) % 4 != 0:
            body.append(0)
        sh_off = len(body)
        sh_null = struct.pack("<10I", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        sh_dyn = struct.pack(
            "<10I",
            0,                                                            # sh_name
            6,                                                            # SHT_DYNAMIC
            3,                                                            # SHF_WRITE | SHF_ALLOC
            pt_dyn_off if sh_dyn_addr_override is None else sh_dyn_addr_override,
            pt_dyn_off if sh_dyn_off_override is None else sh_dyn_off_override,
            len(dyn_bytes) if sh_dyn_size_override is None else sh_dyn_size_override,
            0,                                                            # sh_link
            0,                                                            # sh_info
            4,                                                            # sh_addralign
            8 if sh_entsize_override is None else sh_entsize_override,    # sh_entsize
        )
        body.extend(sh_null)
        body.extend(sh_dyn)
        sh_num = 2
    else:
        sh_off = 0
        sh_num = 0

    if e_shoff_override is not None:
        sh_off = e_shoff_override
    if e_shnum_override is not None:
        sh_num = e_shnum_override

    e_ident = struct.pack("<4sBBBB8s", b"\x7fELF", ei_class, ei_data, ei_version, 0, b"\x00" * 8)
    ehdr = e_ident + struct.pack(
        "<HHIIIIIHHHHHH",
        e_type,
        e_machine,
        e_version,
        0,          # e_entry
        ph_off,     # e_phoff
        sh_off,     # e_shoff
        0x81,       # e_flags (v81)
        ehdr_size,  # e_ehsize
        phdr_size if e_phentsize_override is None else e_phentsize_override,
        len(phdrs) if e_phnum_override is None else e_phnum_override,
        shdr_size if e_shentsize_override is None else e_shentsize_override,
        sh_num,     # e_shnum
        0,          # e_shstrndx
    )
    body[0:ehdr_size] = ehdr

    result = bytes(body)
    if truncate_to is not None:
        result = result[:truncate_to]
    return result


def read_dyn_entries(elf_bytes, dyn_off=0x100, count=None):
    if count is None:
        # Read from PT_DYNAMIC
        e_phoff = struct.unpack_from("<I", elf_bytes, 28)[0]
        e_phentsize, e_phnum = struct.unpack_from("<HH", elf_bytes, 42)
        for i in range(e_phnum):
            p_type, p_off, _va, _pa, p_fsz, _msz, _fl, _al = struct.unpack_from(
                "<8I", elf_bytes, e_phoff + i * e_phentsize
            )
            if p_type == 2:
                dyn_off = p_off
                count = p_fsz // 8
                break
    return [
        struct.unpack_from("<II", elf_bytes, dyn_off + i * 8)
        for i in range(count)
    ]


class TestAddDtHexagonVer(unittest.TestCase):
    def test_happy_path_default_and_custom_versions(self):
        base_entries = [
            (0x0E, 0x10),  # DT_SONAME
            (0x04, 0x20),  # DT_HASH
            (0x00, 0x00),  # DT_NULL (slot to overwrite)
            (0x00, 0x00),  # DT_NULL (spare terminator)
        ]
        raw = make_synthetic_elf(base_entries)

        for ver in (3, 4, 0x10, 0xFFFFFFFF):
            patched = MOD.inject_dt_hexagon_ver(raw, version=ver)
            self.assertEqual(len(patched), len(raw))
            entries = read_dyn_entries(patched)
            self.assertEqual(
                entries,
                [
                    (0x0E, 0x10),
                    (0x04, 0x20),
                    (MOD.DT_HEXAGON_VER, ver),
                    (0x00, 0x00),
                ],
            )
            # Only the 8-byte slot at 0x100 + 2*8 may differ.
            slot_start = 0x100 + 16
            self.assertEqual(patched[:slot_start], raw[:slot_start])
            self.assertEqual(patched[slot_start + 8 :], raw[slot_start + 8 :])

    def test_happy_path_without_section_headers(self):
        raw = make_synthetic_elf(
            [(0x0E, 0x10), (0x00, 0x00), (0x00, 0x00)],
            include_shdr=False,
        )
        patched = MOD.inject_dt_hexagon_ver(raw, version=3)
        self.assertEqual(
            read_dyn_entries(patched),
            [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 3), (0x00, 0x00)],
        )

    def test_duplicate_tag_rejected_and_allow_replace(self):
        # Single existing DT_HEXAGON_VER with NO extra spare DT_NULL
        raw = make_synthetic_elf(
            [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 3), (0x00, 0x00)]
        )
        with self.assertRaisesRegex(MOD.ElfError, "already present"):
            MOD.inject_dt_hexagon_ver(raw, version=3, allow_replace=False)
        with self.assertRaisesRegex(MOD.ElfError, "already present"):
            MOD.inject_dt_hexagon_ver(raw, version=4, allow_replace=False)

        replaced = MOD.inject_dt_hexagon_ver(raw, version=4, allow_replace=True)
        self.assertEqual(
            read_dyn_entries(replaced),
            [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 4), (0x00, 0x00)],
        )

        # Duplicate DT_HEXAGON_VER entries must always fail, even with allow_replace
        dup = make_synthetic_elf(
            [(MOD.DT_HEXAGON_VER, 3), (MOD.DT_HEXAGON_VER, 4), (0x00, 0x00)]
        )
        with self.assertRaisesRegex(MOD.ElfError, "duplicate"):
            MOD.inject_dt_hexagon_ver(dup, version=5, allow_replace=True)

        # --allow-replace must still reject dirty trailing entries after DT_NULL
        dirty_after_null = make_synthetic_elf(
            [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 3), (0x00, 0x00), (0x04, 0x20)]
        )
        with self.assertRaisesRegex(MOD.ElfError, "non-zero dynamic entry"):
            MOD.inject_dt_hexagon_ver(dirty_after_null, version=4, allow_replace=True)

        dirty_null_val = make_synthetic_elf(
            [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 3), (0x00, 0x99)]
        )
        with self.assertRaisesRegex(MOD.ElfError, "non-zero dynamic entry"):
            MOD.inject_dt_hexagon_ver(dirty_null_val, version=4, allow_replace=True)

    def test_missing_spare_slot_and_bad_terminator_rejected(self):
        no_spare = make_synthetic_elf([(0x0E, 0x10), (0x00, 0x00)])
        with self.assertRaisesRegex(MOD.ElfError, "no spare DT_NULL"):
            MOD.inject_dt_hexagon_ver(no_spare, version=3)

        no_null = make_synthetic_elf([(0x0E, 0x10), (0x04, 0x20)])
        with self.assertRaisesRegex(MOD.ElfError, "not terminated by DT_NULL"):
            MOD.inject_dt_hexagon_ver(no_null, version=3)

        garbage_after_null = make_synthetic_elf(
            [(0x0E, 0x10), (0x00, 0x00), (0x04, 0x20)]
        )
        with self.assertRaisesRegex(MOD.ElfError, "non-zero dynamic entry"):
            MOD.inject_dt_hexagon_ver(garbage_after_null, version=3)

        nonzero_null_val = make_synthetic_elf(
            [(0x0E, 0x10), (0x00, 0x99), (0x00, 0x00)]
        )
        with self.assertRaisesRegex(MOD.ElfError, "non-zero dynamic entry"):
            MOD.inject_dt_hexagon_ver(nonzero_null_val, version=3)

    def test_invalid_elf_headers_rejected(self):
        good_entries = [(0x0E, 0x10), (0x00, 0x00), (0x00, 0x00)]

        with self.assertRaisesRegex(MOD.ElfError, "not an ELF"):
            MOD.inject_dt_hexagon_ver(b"NOT_ELF" + b"\x00" * 100)

        with self.assertRaisesRegex(MOD.ElfError, "too small"):
            MOD.inject_dt_hexagon_ver(b"\x7fELF" + b"\x00" * 10)

        with self.assertRaisesRegex(MOD.ElfError, "ELFCLASS32"):
            MOD.inject_dt_hexagon_ver(make_synthetic_elf(good_entries, ei_class=2))

        with self.assertRaisesRegex(MOD.ElfError, "ELFDATA2LSB"):
            MOD.inject_dt_hexagon_ver(make_synthetic_elf(good_entries, ei_data=2))

        with self.assertRaisesRegex(MOD.ElfError, "ET_DYN"):
            MOD.inject_dt_hexagon_ver(make_synthetic_elf(good_entries, e_type=2))

        with self.assertRaisesRegex(MOD.ElfError, "EM_HEXAGON"):
            MOD.inject_dt_hexagon_ver(make_synthetic_elf(good_entries, e_machine=183))

        with self.assertRaisesRegex(MOD.ElfError, "no PT_DYNAMIC"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, include_pt_dynamic=False)
            )

        with self.assertRaisesRegex(MOD.ElfError, "2 PT_DYNAMIC"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, extra_pt_dynamic=True)
            )

        with self.assertRaisesRegex(MOD.ElfError, "FileSiz"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, dyn_memsz_override=16)
            )

        with self.assertRaisesRegex(MOD.ElfError, "multiple of 8"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, dyn_filesz_override=12, dyn_memsz_override=12)
            )

        with self.assertRaisesRegex(MOD.ElfError, "exceeds file size"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, include_shdr=False, truncate_to=0x108)
            )

        with self.assertRaisesRegex(MOD.ElfError, "SHT_DYNAMIC"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, sh_dyn_size_override=16)
            )

        with self.assertRaisesRegex(MOD.ElfError, "SHT_DYNAMIC"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, sh_dyn_off_override=0x104)
            )

        with self.assertRaisesRegex(MOD.ElfError, "SHT_DYNAMIC"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, sh_dyn_addr_override=0x200)
            )

        with self.assertRaisesRegex(MOD.ElfError, "Elf32_Phdr size"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, e_phentsize_override=28)
            )

        with self.assertRaisesRegex(MOD.ElfError, "PN_XNUM"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, e_phnum_override=0xFFFF)
            )

        with self.assertRaisesRegex(MOD.ElfError, "overlaps ELF32 header"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, dyn_off_override=32)
            )

        with self.assertRaisesRegex(MOD.ElfError, "Elf32_Shdr size"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, e_shentsize_override=36)
            )

        with self.assertRaisesRegex(MOD.ElfError, "sh_entsize"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, sh_entsize_override=16)
            )

        # sh_entsize == 0 is permitted by the ELF spec and must be accepted
        patched_zero_es = MOD.inject_dt_hexagon_ver(
            make_synthetic_elf(good_entries, sh_entsize_override=0), version=3
        )
        self.assertEqual(
            read_dyn_entries(patched_zero_es),
            [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 3), (0x00, 0x00)],
        )

        with self.assertRaisesRegex(MOD.ElfError, "inconsistent section header"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, include_shdr=False, e_shoff_override=0x200)
            )

        with self.assertRaisesRegex(MOD.ElfError, "inconsistent section header"):
            MOD.inject_dt_hexagon_ver(
                make_synthetic_elf(good_entries, include_shdr=False, e_shnum_override=2)
            )

    def test_invalid_versions_rejected(self):
        raw = make_synthetic_elf([(0x0E, 0x10), (0x00, 0x00), (0x00, 0x00)])
        for bad in (0, -1, 0x100000000, True):
            with self.assertRaises(MOD.ElfError):
                MOD.inject_dt_hexagon_ver(raw, version=bad)

        for bad_str in (
            "",
            "0",
            "-1",
            "0x0",
            "0x100000000",
            "xyz",
            "0b11",
            "0B11",
            "0o7",
            "0O7",
            "1_000",
            "0x1_0",
            "+3",
            "+0x3",
        ):
            with self.assertRaises(Exception, msg=f"expected failure for {bad_str!r}"):
                MOD.parse_version(bad_str)

        self.assertEqual(MOD.parse_version("3"), 3)
        self.assertEqual(MOD.parse_version("0x3"), 3)
        self.assertEqual(MOD.parse_version("0x10"), 16)
        self.assertEqual(MOD.parse_version("0X10"), 16)

    def test_cli_output_and_inplace_atomic(self):
        raw = make_synthetic_elf([(0x0E, 0x10), (0x00, 0x00), (0x00, 0x00)])
        with tempfile.TemporaryDirectory() as tmpdir:
            in_path = os.path.join(tmpdir, "in.so")
            out_path = os.path.join(tmpdir, "out.so")
            with open(in_path, "wb") as f:
                f.write(raw)
            os.chmod(in_path, 0o755)

            # 1) -o output leaves input untouched and preserves permissions
            res = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--version", "0x10", in_path, "-o", out_path],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            with open(in_path, "rb") as f:
                self.assertEqual(f.read(), raw)
            with open(out_path, "rb") as f:
                out_bytes = f.read()
            self.assertEqual(
                read_dyn_entries(out_bytes),
                [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 16), (0x00, 0x00)],
            )
            self.assertEqual(stat.S_IMODE(os.stat(out_path).st_mode), 0o755)

            # 2) In-place atomic overwrite
            res = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--version", "4", in_path],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            with open(in_path, "rb") as f:
                in_patched = f.read()
            self.assertEqual(
                read_dyn_entries(in_patched),
                [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 4), (0x00, 0x00)],
            )
            self.assertEqual(stat.S_IMODE(os.stat(in_path).st_mode), 0o755)

            # 3) Running again without --allow-replace fails and leaves file untouched
            res = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--version", "5", in_path],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("already present", res.stderr)
            with open(in_path, "rb") as f:
                self.assertEqual(f.read(), in_patched)

            # 4) Running again with --allow-replace succeeds
            res = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--allow-replace", "--version", "5", in_path],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            with open(in_path, "rb") as f:
                in_replaced = f.read()
            self.assertEqual(
                read_dyn_entries(in_replaced),
                [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 5), (0x00, 0x00)],
            )

            # 5) Ensure no temporary files were left behind
            self.assertEqual(sorted(os.listdir(tmpdir)), ["in.so", "out.so"])

    def test_cli_readonly_input_mode_masking_and_symlink(self):
        raw = make_synthetic_elf([(0x0E, 0x10), (0x00, 0x00), (0x00, 0x00)])
        with tempfile.TemporaryDirectory() as tmpdir:
            # 1) Read-only (0o444) input with -o succeeds and preserves 0o444
            ro_in = os.path.join(tmpdir, "ro_in.so")
            ro_out = os.path.join(tmpdir, "ro_out.so")
            with open(ro_in, "wb") as f:
                f.write(raw)
            os.chmod(ro_in, 0o444)

            res = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--version", "3", ro_in, "-o", ro_out],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            with open(ro_in, "rb") as f:
                self.assertEqual(f.read(), raw)
            with open(ro_out, "rb") as f:
                self.assertEqual(
                    read_dyn_entries(f.read()),
                    [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 3), (0x00, 0x00)],
                )
            self.assertEqual(stat.S_IMODE(os.stat(ro_out).st_mode), 0o444)

            # 2) write_atomic strips special bits (setuid/setgid/sticky) via & 0o777
            masked_out = os.path.join(tmpdir, "masked.so")
            MOD.write_atomic(masked_out, raw, 0o7755)
            self.assertEqual(stat.S_IMODE(os.stat(masked_out).st_mode), 0o755)

            # 3) In-place update via a symlink updates the target and keeps the symlink
            real_target = os.path.join(tmpdir, "real_target.so")
            sym_path = os.path.join(tmpdir, "link.so")
            with open(real_target, "wb") as f:
                f.write(raw)
            os.chmod(real_target, 0o644)
            os.symlink(real_target, sym_path)

            res_sym = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--version", "7", sym_path],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res_sym.returncode, 0, msg=res_sym.stderr)
            self.assertTrue(os.path.islink(sym_path))
            self.assertEqual(os.readlink(sym_path), real_target)
            with open(real_target, "rb") as f:
                self.assertEqual(
                    read_dyn_entries(f.read()),
                    [(0x0E, 0x10), (MOD.DT_HEXAGON_VER, 7), (0x00, 0x00)],
                )

    def test_real_hexagon_lld_elf_if_toolchain_present(self):
        def resolve_exec(candidate):
            if not candidate:
                return None
            if os.sep in candidate:
                return candidate if (os.path.isfile(candidate) and os.access(candidate, os.X_OK)) else None
            return shutil.which(candidate)

        hexagon_clang_env = os.environ.get("HEXAGON_CLANG", "").strip()
        if hexagon_clang_env:
            clang = resolve_exec(hexagon_clang_env)
            toolchain_bin = os.path.dirname(clang) if clang else os.path.dirname(hexagon_clang_env)
        else:
            toolchain = os.environ.get(
                "NPU_TOOLCHAIN_DIR", os.path.expanduser("~/opt/hexagon-llvm")
            )
            toolchain_bin = os.path.join(toolchain, "bin")
            clang = resolve_exec(os.path.join(toolchain_bin, "clang"))

        lld = resolve_exec(os.path.join(toolchain_bin, "ld.lld")) if toolchain_bin else resolve_exec("ld.lld")
        readelf_env = os.environ.get("LLVM_READELF", "").strip()
        readelf = (
            resolve_exec(readelf_env)
            if readelf_env
            else resolve_exec(os.path.join(toolchain_bin, "llvm-readelf") if toolchain_bin else "llvm-readelf")
        )

        missing = [
            name
            for name, path in (("clang", clang), ("ld.lld", lld), ("llvm-readelf", readelf))
            if path is None
        ]
        if missing:
            self.skipTest(
                f"Hexagon LLVM toolchain tool(s) not executable ({', '.join(missing)})"
            )

        with tempfile.TemporaryDirectory() as tmpdir:
            src = os.path.join(tmpdir, "tiny.c")
            obj = os.path.join(tmpdir, "tiny.o")
            so_plain = os.path.join(tmpdir, "libtiny_plain.so")
            so_spare = os.path.join(tmpdir, "libtiny_spare.so")
            with open(src, "w", encoding="utf-8") as f:
                f.write(
                    '__attribute__((visibility("default"))) int tiny_skel_invoke(int x) { return x + 1; }\n'
                )

            env = os.environ.copy()
            if toolchain_bin:
                env["PATH"] = toolchain_bin + ":" + env.get("PATH", "")

            subprocess.run(
                [
                    clang,
                    "--target=hexagon-unknown-elf",
                    "-mcpu=hexagonv81",
                    "-O2",
                    "-fPIC",
                    "-ffreestanding",
                    "-fvisibility=hidden",
                    "-c",
                    src,
                    "-o",
                    obj,
                ],
                check=True,
                env=env,
            )

            base_ld = [
                clang,
                "--target=hexagon-unknown-elf",
                "-mcpu=hexagonv81",
                "-shared",
                "-fPIC",
                "-nostdlib",
                "-fuse-ld=lld",
                "-Wl,--hash-style=sysv",
                "-Wl,-Bsymbolic",
                "-Wl,--no-rosegment",
                "-Wl,-z,max-page-size=0x1000",
                "-Wl,-z,norelro",
                "-Wl,-z,nognustack",
                "-Wl,-z,separate-loadable-segments",
                "-Wl,--gc-sections",
                obj,
            ]

            subprocess.run(
                base_ld + ["-Wl,-soname,libtiny_plain.so", "-o", so_plain],
                check=True,
                env=env,
            )
            # Plain LLD output has no spare slot and must be cleanly rejected
            res_plain = subprocess.run(
                [sys.executable, SCRIPT_PATH, so_plain],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(res_plain.returncode, 0)
            self.assertIn("no spare DT_NULL", res_plain.stderr)

            # With dynamic-spare-slot.ld, injection succeeds and llvm-readelf shows HEXAGON_VER 3
            subprocess.run(
                base_ld
                + [
                    "-Xlinker",
                    "-T",
                    "-Xlinker",
                    SPARE_LD_PATH,
                    "-Wl,-soname,libtiny_spare.so",
                    "-o",
                    so_spare,
                ],
                check=True,
                env=env,
            )
            res_spare = subprocess.run(
                [sys.executable, SCRIPT_PATH, "--version", "3", so_spare],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res_spare.returncode, 0, msg=res_spare.stderr)

            dyn = subprocess.run(
                [readelf, "-d", so_spare],
                capture_output=True,
                text=True,
                check=True,
            ).stdout
            self.assertRegex(dyn, r"0x70000001\s+\(HEXAGON_VER\)\s+3\b")


if __name__ == "__main__":
    unittest.main(verbosity=2)
