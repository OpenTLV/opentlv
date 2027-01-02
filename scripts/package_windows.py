"""Build and verify two reproducible Windows Release ZIPs in an x64-hosted v143 developer prompt."""

import argparse
from functools import partial
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import zipfile
import zlib

import native_package_contract as contract

ROOT = contract.ROOT
sys.path.insert(0, str(ROOT / "tests"))
from native_package_build import manifest_members, package_pair, stage_public_files
from check_windows_native import check_relocated, inspect_libraries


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


def write_archive(prefix, archive, manifest):
    members = manifest_members(prefix, manifest)
    with zipfile.ZipFile(archive, "w") as output:
        for path in members:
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
    # CMake 3.x emits the architecture as an unquoted token and 4.x quotes it.
    identity = dict(re.findall(r'^set\(CMAKE_C_COMPILER_(ID|VERSION|ARCHITECTURE_ID) "?([\w.]+)"?\)$',
                               identity_file.read_text(), re.MULTILINE))
    if (identity["ID"] != "MSVC" or not identity["VERSION"].startswith("19.44.")
            or identity["ARCHITECTURE_ID"].lower() != arch):
        raise ValueError(f"unexpected C compiler or architecture in {identity_file}")

    subprocess.run(["cmake", "--build", build, "--config", "Release"], check=True)
    subprocess.run(["cmake", "--install", build, "--config", "Release"], check=True)
    stage_public_files(source, build, prefix, revision, version)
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


def package(arch, revision, output):
    compiler, sdk = toolchain(arch)
    print(f"Packaging {revision} with {compiler}, Windows SDK {sdk}", flush=True)
    print(f"Python {sys.version.split()[0]}, zlib {zlib.ZLIB_RUNTIME_VERSION}", flush=True)
    subprocess.run(["cmake", "--version"], check=True)
    subprocess.run(["ninja", "--version"], check=True)
    package_pair("windows", arch, revision, output,
                 partial(build_archive, revision=revision, compiler=compiler, sdk=sdk, arch=arch),
                 partial(check_relocated, compiler=compiler, modules=contract.MODULES))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=("x64", "x86"), required=True)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()
    package(args.arch, args.source_sha, args.output_dir.resolve())
