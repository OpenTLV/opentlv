"""Verify the native archive contract using synthetic payloads for all platforms."""

import hashlib
import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
import zipfile

from jsonschema import Draft202012Validator, ValidationError

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import native_package_contract as contract


REVISION = "ab" * 20
PLATFORMS = {
    "windows": dict(compiler="MSVC", toolset="v143", tools_version="14.38.33130",
                    crt="MultiThreadedDLL", redist_min="14.38.33130", sdk="10.0.22621.0"),
    "linux": dict(compiler="GNU", glibc_min="2.28", glibc_required="2.17", sysroot_id="test-sysroot"),
    "macos": dict(compiler="AppleClang", deployment_target="11.0", sdk="14.0"),
}


def fixture(os_name, arch, linkage):
    paths = [p.relative_to(contract.ROOT).as_posix()
             for p in (contract.ROOT / "include").rglob("*") if p.is_file()]
    paths.extend("lib/cmake/OpenTLV/" + name for name in (
        "OpenTLVConfig.cmake", "OpenTLVConfigVersion.cmake", "OpenTLVConfig-release.cmake"))
    paths.append("share/licenses/OpenTLV/LICENSE")
    paths.extend("share/OpenTLV/examples/" + name for name in (
        "c99/CMakeLists.txt", "c99/ber.c", "cpp17/CMakeLists.txt", "cpp17/document.cpp"))
    links = {}
    for module in contract.MODULES:
        if os_name == "windows":
            paths.append(f"lib/opentlv_{module}.lib")
            if linkage == "shared":
                paths.append(f"bin/opentlv_{module}.dll")
        elif linkage == "static":
            paths.append(f"lib/libopentlv_{module}.a")
        else:
            stem = "libopentlv_" + module
            linker, binary = ((".so", ".so.1") if os_name == "linux" else (".dylib", ".1.dylib"))
            paths.append("lib/" + stem + binary)
            links["lib/" + stem + linker] = stem + binary
    files = {path: path.encode() for path in paths}
    files.update(links)
    records = {}
    for path, data in files.items():
        if isinstance(data, str):
            records[path] = dict(type="symlink", target=data, sha256=hashlib.sha256(data.encode()).hexdigest())
        else:
            records[path] = dict(type="file", sha256=hashlib.sha256(data).hexdigest())
    manifest = dict(schema_version=1, version="0.4.0", source_sha=REVISION, compiler_version="19.0",
                    target=dict(os=os_name, arch=arch, **PLATFORMS[os_name]), linkage=linkage,
                    abi=dict(configuration="Release", c_standard=99, c_extensions=False,
                             cxx_interface=17, c_flags=[], link_flags=[]), files=records)
    return files, manifest


def write_archive(path, root, files, manifest):
    members = {**files, "opentlv-native.json": json.dumps(manifest).encode()}
    if path.suffix == ".zip":
        with zipfile.ZipFile(path, "w") as archive:
            for name, data in members.items():
                archive.writestr(root + "/" + name, data)
    else:
        with tarfile.open(path, "w:gz") as archive:
            for name, data in members.items():
                entry = tarfile.TarInfo(root + "/" + name)
                if isinstance(data, str):
                    entry.type = tarfile.SYMTYPE
                    entry.linkname = data
                    archive.addfile(entry)
                else:
                    entry.size = len(data)
                    archive.addfile(entry, io.BytesIO(data))


class NativePackageContract(unittest.TestCase):
    def test_matrix(self):
        Draft202012Validator.check_schema(contract.SCHEMA)
        expected = [(os_name, arch, linkage) for os_name, arch in (
            ("windows", "x64"), ("windows", "x86"), ("linux", "x64"),
            ("linux", "arm64"), ("macos", "arm64")) for linkage in ("static", "shared")]
        matrix = list(contract.packages())
        self.assertEqual([variant for _, _, variant in matrix], expected)
        with tempfile.TemporaryDirectory() as scratch:
            for name, root, variant in matrix:
                with self.subTest(name=name):
                    self.assertEqual(root, "opentlv-0.4.0-" + "-".join(variant))
                    self.assertEqual(name, root + (".zip" if variant[0] == "windows" else ".tar.gz"))
                    path = Path(scratch) / name
                    write_archive(path, root, *fixture(*variant))
                    contract.verify(path, REVISION)

    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        self.addCleanup(self.scratch.cleanup)
        self.root = "opentlv-0.4.0-linux-x64-shared"
        self.path = Path(self.scratch.name) / (self.root + ".tar.gz")
        self.files, self.manifest = fixture("linux", "x64", "shared")

    def rejects(self, message):
        write_archive(self.path, self.root, self.files, self.manifest)
        with self.assertRaisesRegex((ValueError, ValidationError), message):
            contract.verify(self.path, REVISION)

    def test_wrong_root(self):
        self.root = "other"
        self.rejects("outside expected root")

    def test_stale_revision(self):
        self.manifest["source_sha"] = "0" * 40
        self.rejects("source revision")

    def test_mislabeled_architecture(self):
        self.manifest["target"]["arch"] = "arm64"
        self.rejects("archive name")

    def test_missing_header_in_manifest_and_archive(self):
        del self.files["include/opentlv/tlv.hpp"], self.manifest["files"]["include/opentlv/tlv.hpp"]
        self.rejects("missing")

    def test_modified_payload(self):
        self.files["share/licenses/OpenTLV/LICENSE"] = b"changed"
        self.rejects("inventory differs")

    def test_unexpected_binary(self):
        self.files["bin/other"] = b"extra"
        self.manifest["files"]["bin/other"] = dict(type="file", sha256=hashlib.sha256(b"extra").hexdigest())
        self.rejects("extra")

    def test_dangling_library_link(self):
        target = "libopentlv_core.so.2"
        self.files["lib/libopentlv_core.so"] = target
        self.manifest["files"]["lib/libopentlv_core.so"].update(
            target=target, sha256=hashlib.sha256(target.encode()).hexdigest())
        self.rejects("broken or cyclic")

    def test_glibc_above_floor(self):
        self.manifest["target"]["glibc_required"] = "2.34"
        self.rejects("exceeds")

    def test_missing_abi_field(self):
        del self.manifest["abi"]["c_flags"]
        self.rejects("required property")

    def test_platform_baselines(self):
        validator = Draft202012Validator(contract.SCHEMA)
        for os_name, arch, field, invalid in (
                ("windows", "x86", "crt", "MultiThreaded"),
                ("windows", "x64", "toolset", "v142"),
                ("linux", "arm64", "glibc_min", "2.34"),
                ("macos", "arm64", "deployment_target", "12.0")):
            with self.subTest(field=field):
                _, manifest = fixture(os_name, arch, "static")
                manifest["target"][field] = invalid
                self.assertFalse(validator.is_valid(manifest))


if __name__ == "__main__":
    unittest.main()
