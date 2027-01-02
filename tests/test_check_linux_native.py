"""Exercise ELF version-needs and mixed-architecture rejection on Linux package builds."""

import os
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

from check_linux_native import check_headers, required_glibc

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from native_package_contract import inventory
from native_package_build import write_tar_archive


class LinuxNativeChecks(unittest.TestCase):
    def test_only_required_symbol_versions_count(self):
        report = """Version definition section '.gnu.version_d' contains 1 entry:
  0x0010: Rev: 1  Flags: none  Index: 2  Cnt: 1  Name: GLIBC_2.40
Version needs section '.gnu.version_r' contains 1 entry:
  0x0010: Name: GLIBC_2.2.5  Flags: none  Version: 2
  0x0020: Name: GLIBC_2.17  Flags: none  Version: 3
"""
        self.assertEqual(max(required_glibc(report)), (2, 17))
        self.assertEqual(required_glibc("No version information found in this file."), [])

    def test_private_and_above_floor_requirements_fail(self):
        for version in ("GLIBC_PRIVATE", "GLIBC_2.29", "GLIBC_ABI_DT_RELR"):
            with self.subTest(version=version), self.assertRaises(ValueError):
                required_glibc(f"Version needs section '.gnu.version_r'\n  0x0010: Name: {version}")

    def test_each_static_archive_member_must_match(self):
        row = """  Class: ELF64
  Data: 2's complement, little endian
  Machine: AArch64
  Type: REL (Relocatable file)
"""
        for other in (row.replace("AArch64", "Advanced Micro Devices X86-64"), ""):
            with patch("check_linux_native.tool_output", return_value=row + other):
                with self.assertRaises(ValueError):
                    check_headers("readelf", Path("library.a"), "arm64", {"REL"}, 2)

    @unittest.skipUnless(sys.platform == "linux", "requires POSIX library symlinks")
    def test_tar_preserves_library_aliases_and_normalizes_metadata(self):
        with tempfile.TemporaryDirectory() as scratch:
            work = Path(scratch)
            copies = []
            for attempt in (1, 2):
                prefix = work / str(attempt)
                lib = prefix / "lib"
                lib.mkdir(parents=True)
                binary = lib / "libopentlv_core.so.1"
                binary.write_bytes(b"payload")
                binary.chmod(0o644 if attempt == 1 else 0o755)
                os.utime(binary, (attempt, attempt))
                (lib / "libopentlv_core.so").symlink_to(binary.name)
                archive = prefix.parent / "candidate.tar.gz"
                write_tar_archive(prefix, archive, {})
                manifest, files = inventory(archive, "candidate")
                self.assertEqual(manifest["files"], files)
                self.assertEqual(files["lib/libopentlv_core.so"]["target"], binary.name)
                copies.append(archive.read_bytes())
            self.assertEqual(*copies)
            with tarfile.open(archive) as tar:
                tar.extractall(work / "moved prefix", filter="data")
            alias = work / "moved prefix/candidate/lib/libopentlv_core.so"
            self.assertTrue(alias.is_symlink())
            self.assertEqual(alias.read_bytes(), b"payload")
