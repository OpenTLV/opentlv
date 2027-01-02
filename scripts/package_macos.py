"""Build, inspect and relocate the macOS arm64 static and shared Release archives."""

import argparse
from functools import partial
import os
from pathlib import Path
import platform
import re
import subprocess
import zlib

import native_package_contract as contract
from native_package_build import package_pair, stage_public_files, write_tar_archive
from check_macos_native import apple, inspect, loaded_modules
from check_symbols import tool_output


class Toolchain:
    def __init__(self):
        if (platform.system(), platform.machine()) != ("Darwin", "arm64"):
            raise ValueError("use a native Apple Silicon macOS host")
        self.sdk = tool_output("xcrun", "--sdk", "macosx", "--show-sdk-version").strip()
        self.sysroot = tool_output("xcrun", "--sdk", "macosx", "--show-sdk-path").strip()
        identity = apple("clang", "--version")
        version = re.match(r"Apple clang version ([\d.]+) ", identity)
        xcode = tool_output("xcodebuild", "-version").splitlines()
        if xcode != ["Xcode 16.4", "Build version 16F6"] or self.sdk != "15.5" or not version:
            raise ValueError(f"expected Xcode 16.4 (16F6), Apple Clang and macOS SDK 15.5: {xcode}, {self.sdk}, {identity}")
        self.version = version[1]
        print(f"{xcode}, macOS SDK {self.sdk}\n{identity}", flush=True)

    def configure(self, source, build, *options, cxx=False):
        lang, compiler = ("CXX", "clang++") if cxx else ("C", "clang")
        compiler_path = tool_output("xcrun", "--sdk", "macosx", "--find", compiler).strip()
        subprocess.run(["cmake", "-S", source, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                        f"-DCMAKE_{lang}_COMPILER={compiler_path}", "-DCMAKE_OSX_ARCHITECTURES=arm64",
                        "-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0", f"-DCMAKE_OSX_SYSROOT={self.sysroot}",
                        "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF",
                        *options], check=True)


def build_archive(work, source, archive, revision, toolchain, linkage):
    prefix = work / "stage"
    build = work / "build"
    shared = linkage == "shared"
    release_flags = ["-O2", "-DNDEBUG"]
    toolchain.configure(source, build, f"-DCMAKE_INSTALL_PREFIX={prefix}", "-DCMAKE_INSTALL_LIBDIR=lib",
                        "-DCMAKE_BUILD_WITH_INSTALL_RPATH=ON", "-DCMAKE_BUILD_WITH_INSTALL_NAME_DIR=ON",
                        "-DCMAKE_C_FLAGS_RELEASE=" + " ".join(release_flags),
                        "-DBUILD_SHARED_LIBS=" + ("ON" if shared else "OFF"))
    subprocess.run(["cmake", "--build", build], check=True)
    subprocess.run(["cmake", "--install", build], check=True)
    version = contract.SCHEMA["properties"]["version"]["const"]
    stage_public_files(source, build, prefix, revision, version)
    inspect(prefix, linkage, contract.MODULES, toolchain.sdk)
    target_flags = ["-arch", "arm64", "-mmacosx-version-min=11.0"]
    manifest = dict(schema_version=1, version=version, source_sha=revision, linkage=linkage,
                    compiler_version=toolchain.version,
                    target=dict(os="macos", arch="arm64", compiler="AppleClang", deployment_target="11.0",
                                sdk=toolchain.sdk),
                    abi=dict(configuration="Release", c_standard=99, c_extensions=False, cxx_interface=17,
                             c_flags=[*release_flags, *target_flags, "-std=c99"]
                             + (["-fPIC", "-fvisibility=hidden"] if shared else []),
                             link_flags=target_flags if shared else []))
    write_tar_archive(prefix, archive, manifest)


def check_relocated(prefix, work, toolchain, linkage):
    toolchain.configure(contract.ROOT / "tests/native_imports", work / "imports",
                        f"-DPACKAGE_PREFIX={prefix}", f"-DLINKAGE={linkage}")
    for example, modules in (("c99", ("ber", "format_io", "core")),
                             ("cpp17", ("document", "io", "format_io", "core"))):
        build = work / example
        toolchain.configure(prefix / "share/OpenTLV/examples" / example, build, f"-DCMAKE_PREFIX_PATH={prefix}",
                            cxx=(example == "cpp17"))
        cache = (build / "CMakeCache.txt").read_text().splitlines()
        if f"OpenTLV_DIR:PATH={prefix}/lib/cmake/OpenTLV" not in cache:
            raise ValueError(f"{example}: CMake selected another installation")
        subprocess.run(["cmake", "--build", build], check=True)
        result = subprocess.run([build / "example"], env={**os.environ, "DYLD_PRINT_LIBRARIES": "1"},
                                stderr=subprocess.PIPE, text=True, check=True)
        actual = loaded_modules(result.stderr)
        expected = {(prefix / "lib" / f"libopentlv_{module}.dylib").resolve()
                    for module in modules} if linkage == "shared" else set()
        if actual != expected:
            raise ValueError(f"{example}: expected {expected}, loaded {actual}\n{result.stderr}")
        print(f"PASS relocated {linkage} {example}: {sorted(str(path) for path in actual)}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()
    for variable in os.environ:
        if os.environ[variable] and (variable.startswith("DYLD_") or variable in (
                "CFLAGS", "CXXFLAGS", "LDFLAGS", "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH",
                "LIBRARY_PATH", "CMAKE_TOOLCHAIN_FILE")):
            parser.error(f"unset {variable} before packaging")
    os.environ["ZERO_AR_DATE"] = "1"
    compiler = Toolchain()
    print(f"Python {platform.python_version()}, zlib {zlib.ZLIB_RUNTIME_VERSION}", flush=True)
    subprocess.run(["cmake", "--version"], check=True)
    subprocess.run(["ninja", "--version"], check=True)
    package_pair("macos", "arm64", args.source_sha, args.output_dir.resolve(),
                 partial(build_archive, revision=args.source_sha, toolchain=compiler),
                 partial(check_relocated, toolchain=compiler))
