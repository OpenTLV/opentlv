"""Build and verify two reproducible Windows Release ZIPs in an x64-hosted v143 developer prompt."""

import argparse
import filecmp
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import zipfile
import zlib

import native_package_contract as contract

ROOT = contract.ROOT
sys.path.insert(0, str(ROOT / "tests"))
from check_cmake_package import check_install_tree
from check_windows_native import check_relocated, inspect_libraries


def clean_revision(source, revision):
    def git(*args):
        return subprocess.check_output(["git", "-C", source, *args], text=True).strip()

    if git("rev-parse", "--verify", "HEAD") != revision or git("status", "--porcelain", "--untracked-files=all"):
        raise ValueError(f"{source}: expected a clean checkout of {revision}")
    print(f"Verified clean checkout {revision} at {source}", flush=True)


def toolchain(arch):
    cl = shutil.which("cl.exe")
    if not cl:
        raise ValueError("start an x64-hosted v143 developer prompt for the requested target")
    compiler = Path(cl).resolve()
    tools = compiler.parents[3]
    if (compiler.parent.name.lower() != arch or compiler.parents[1].name.lower() != "hostx64"
            or tools.name != "14.44.35207"):
        raise ValueError(f"expected Hostx64/{arch} from v143 14.44.35207, found {compiler}")
    sdk = os.environ.get("WindowsSDKVersion", "").strip("\\/")
    sdk_root = Path(os.environ["WindowsSdkDir"])
    # The Ninja generator inherits the SDK headers and libraries from the prompt.
    for variable, expected in (("INCLUDE", tools / "include"),
                               ("INCLUDE", sdk_root / "Include" / sdk / "um"),
                               ("LIB", sdk_root / "Lib" / sdk / "um" / arch),
                               ("LIB", tools / "lib" / arch)):
        paths = {Path(p).resolve() for p in os.environ[variable].split(os.pathsep) if p}
        if not expected.is_dir() or expected.resolve() not in paths:
            raise ValueError(f"{variable} does not select {expected}")
    for variable in ("CL", "_CL_", "LINK", "_LINK_", "CMAKE_TOOLCHAIN_FILE"):
        if os.environ.get(variable):
            raise ValueError(f"unset {variable} before packaging")
    return compiler, sdk


def stage_examples(source, prefix, version):
    for name, lang, standard, filename, deps in (
            ("c99", "C", 99, "ber.c", "OpenTLV::ber OpenTLV::format_io"),
            ("cpp17", "CXX", 17, "document.cpp", "OpenTLV::document")):
        dest = prefix / "share/OpenTLV/examples" / name
        dest.mkdir(parents=True)
        shutil.copyfile(source / "examples" / filename, dest / filename)
        project = f"""cmake_minimum_required(VERSION 3.15)
project(OpenTLVExample LANGUAGES {lang})
find_package(OpenTLV {version} EXACT CONFIG REQUIRED)
add_executable(example {filename})
set_target_properties(example PROPERTIES {lang}_STANDARD {standard} {lang}_STANDARD_REQUIRED YES {lang}_EXTENSIONS OFF)
target_link_libraries(example PRIVATE {deps})
enable_testing()
add_test(NAME example COMMAND example)
"""
        (dest / "CMakeLists.txt").write_bytes(project.encode("utf-8"))


def write_archive(prefix, archive, manifest):
    files = sorted(p for p in prefix.rglob("*") if p.is_file())
    manifest["files"] = {p.relative_to(prefix).as_posix(): {
        "type": "file", "sha256": hashlib.sha256(p.read_bytes()).hexdigest()} for p in files}
    manifest_path = prefix / contract.MANIFEST
    manifest_path.write_bytes((json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8"))
    with zipfile.ZipFile(archive, "w") as output:
        for path in sorted([*files, manifest_path], key=lambda p: p.relative_to(prefix).as_posix()):
            name = archive.stem + "/" + path.relative_to(prefix).as_posix()
            entry = zipfile.ZipInfo(name)  # fixed ZIP epoch
            entry.create_system = 3
            entry.external_attr = (stat.S_IFREG | 0o644) << 16
            output.writestr(entry, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)


def build_archive(work, source, archive, revision, compiler, sdk, arch, linkage):
    build = work / "build"
    prefix = work / "stage"
    version = contract.SCHEMA["properties"]["version"]["const"]
    shared = linkage == "shared"
    release_flags = ["/O2", "/Ob2", "/DNDEBUG"]
    link_flags = [f"/MACHINE:{arch.upper()}", "/Brepro"]
    if shared:
        link_flags.append("/INCREMENTAL:NO")
    subprocess.run([
        "cmake", "-S", source, "-B", build, "-G", "Ninja Multi-Config",
        f"-DCMAKE_C_COMPILER={compiler}", "-DCMAKE_CONFIGURATION_TYPES=Release",
        "-DCMAKE_TRY_COMPILE_CONFIGURATION=Release", "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL",
        f'-DCMAKE_C_FLAGS=/experimental:deterministic "/pathmap:{source.parent}=."',
        "-DCMAKE_C_FLAGS_RELEASE=" + " ".join(release_flags),
        "-DCMAKE_SHARED_LINKER_FLAGS=" + " ".join(link_flags), "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_STATIC_LINKER_FLAGS=" + " ".join(link_flags), "-DCMAKE_STATIC_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_INSTALL_LIBDIR=lib", f"-DCMAKE_INSTALL_PREFIX={prefix}",
        "-DBUILD_SHARED_LIBS=" + ("ON" if shared else "OFF"),
    ], check=True)
    identity_file, = (build / "CMakeFiles").glob("*/CMakeCCompiler.cmake")
    identity = dict(re.findall(r'^set\(CMAKE_C_COMPILER_(\w+) "([^"]+)"\)', identity_file.read_text(),
                               re.MULTILINE))
    if (identity["ID"] != "MSVC" or not identity["VERSION"].startswith("19.44.")
            or identity["ARCHITECTURE_ID"].lower() != arch):
        raise ValueError(f"unexpected C compiler or architecture in {identity_file}")

    subprocess.run(["cmake", "--build", build, "--config", "Release"], check=True)
    subprocess.run(["cmake", "--install", build, "--config", "Release"], check=True)
    clean_revision(source, revision)
    stage_examples(source, prefix, version)
    check_install_tree(prefix, (source, build, prefix))
    for installed in (prefix / "include").rglob("*"):
        if installed.is_file() and installed.read_bytes() != (source / installed.relative_to(prefix)).read_bytes():
            raise ValueError(f"installed header differs from the candidate: {installed}")
    if (prefix / "share/licenses/OpenTLV/LICENSE").read_bytes() != (source / "LICENSE").read_bytes():
        raise ValueError("installed license differs from the candidate")
    inspect_libraries(prefix, compiler, arch, linkage, contract.MODULES)
    manifest = dict(schema_version=1, version=version, source_sha=revision, linkage=linkage,
                    compiler_version=identity["VERSION"],
                    target=dict(os="windows", arch=arch, compiler="MSVC", toolset="v143",
                                tools_version=compiler.parents[3].name, sdk=sdk, crt="MultiThreadedDLL",
                                redist_min="14." + identity["VERSION"].split(".", 1)[1]),
                    abi=dict(configuration="Release", c_standard=99, c_extensions=False,
                             cxx_interface=17, c_flags=["/experimental:deterministic", *release_flags, "/MD"],
                             link_flags=link_flags))
    write_archive(prefix, archive, manifest)
    contract.verify(archive, revision)


def package(arch, revision, output):
    if not re.fullmatch(r"[a-f0-9]{40}", revision):
        raise ValueError("--source-sha must be a full Git commit SHA")
    compiler, sdk = toolchain(arch)
    print(f"Packaging {revision} with {compiler}, Windows SDK {sdk}", flush=True)
    print(f"Python {sys.version.split()[0]}, zlib {zlib.ZLIB_RUNTIME_VERSION}", flush=True)
    subprocess.run(["cmake", "--version"], check=True)
    subprocess.run(["ninja", "--version"], check=True)
    output.mkdir(parents=True, exist_ok=True)
    variants = [(name, linkage) for name, _, (os_name, cpu, linkage) in contract.packages()
                if os_name == "windows" and cpu == arch]
    with tempfile.TemporaryDirectory(dir=output) as pending:
        for attempt in ("first", "repeat"):
            with tempfile.TemporaryDirectory(prefix=attempt) as producer:
                work = Path(producer).resolve()
                source = work / "src"
                subprocess.run(["git", "clone", "--quiet", "--shared", "--no-checkout", ROOT, source],
                               check=True)
                subprocess.run(["git", "-C", source, "config", "core.autocrlf", "false"], check=True)
                subprocess.run(["git", "-C", source, "checkout", "--quiet", "--detach", revision], check=True)
                clean_revision(source, revision)
                for name, linkage in variants:
                    archive = work / name
                    build_archive(work / linkage, source, archive, revision, compiler, sdk, arch, linkage)
                    candidate = Path(pending) / name
                    if attempt == "first":
                        shutil.copyfile(archive, candidate)
                    elif not filecmp.cmp(archive, candidate, shallow=False):
                        with zipfile.ZipFile(candidate) as a, zipfile.ZipFile(archive) as b:
                            changed = [p for p in a.namelist() if a.read(p) != b.read(p)]
                        raise ValueError(f"{name}: independent builds differ in {changed}")
        # Inspect the archived install after both producer paths have gone away.
        with tempfile.TemporaryDirectory() as consumer:
            for name, linkage in variants:
                archive = Path(pending) / name
                extracted = Path(consumer) / "extracted"
                moved = Path(consumer) / "moved prefix" / archive.stem
                with zipfile.ZipFile(archive) as package_zip:
                    package_zip.extractall(extracted)
                moved.parent.mkdir(exist_ok=True)
                (extracted / archive.stem).rename(moved)
                check_relocated(moved, Path(consumer) / linkage, compiler, linkage, contract.MODULES)
        for name, _ in variants:
            candidate = Path(pending) / name
            print(f"{hashlib.sha256(candidate.read_bytes()).hexdigest()}  {name}", flush=True)
            candidate.replace(output / name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=("x64", "x86"), required=True)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()
    package(args.arch, args.source_sha, args.output_dir.resolve())
