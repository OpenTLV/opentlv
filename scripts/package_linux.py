"""Build reproducible Linux Release archives using the locked x86-64-hosted GCC toolchains."""

import argparse
from functools import partial
import gzip
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import tarfile
import zlib

import native_package_contract as contract
from native_package_build import manifest_members, package_pair, stage_public_files
from check_linux_native import inspect, LOADERS
from check_symbols import tool_output


class Toolchain:
    def __init__(self, prefix, arch):
        self.arch = arch
        self.cpu = {"x64": "x86_64", "arm64": "aarch64"}[arch]
        triple = self.cpu + "-conda-linux-gnu"
        self.tools = {tool: prefix / "bin" / f"{triple}-{tool}"
                      for tool in ("gcc", "ar", "ranlib", "nm", "objdump", "readelf")}
        cc = self.tools["gcc"]
        self.sysroot = Path(tool_output(cc, "-print-sysroot").strip()).resolve(strict=True)
        if (tool_output(cc, "-dumpmachine").strip() != triple or
                self.sysroot != prefix / triple / "sysroot"):
            raise ValueError(f"{cc}: compiler target or selected sysroot differs from {triple}")
        self.version = tool_output(cc, "-dumpfullversion").strip()
        # The conda driver appends its own prefix as an ELF RUNPATH. Use GCC's
        # built-in link command so the project's installed $ORIGIN controls lookup.
        builtin = tool_output(cc, "-dumpspecs").split("\n\n")
        self.link_spec, = [section for section in builtin if section.startswith("*link_command:")]
        lock = contract.ROOT / ".github/linux-native-toolchain.lock"
        expected = {line for line in lock.read_text().splitlines() if line.startswith("https://")}
        installed = {}
        for file in (prefix / "conda-meta").glob("*.json"):
            record = json.loads(file.read_text())
            installed[record["name"]] = record["url"] + "#" + record["sha256"]
        if set(installed.values()) != expected:
            raise ValueError(f"{prefix}: installed toolchain differs from {lock.name}")
        self.sysroot_id = installed["sysroot_linux-" + ("64" if arch == "x64" else "aarch64")]
        self.c_flags = ["-march=" + ("x86-64" if arch == "x64" else "armv8-a"),
                        "-mtune=generic", "-O2", "-DNDEBUG", "-std=c99"]
        print(f"Host {platform.machine()}, target {triple}, GCC {self.version}, sysroot {self.sysroot_id}",
              flush=True)

    def configure(self, source, build, *options):
        build.mkdir(parents=True, exist_ok=True)
        specs = build / "release.specs"
        specs.write_text(self.link_spec + "\n\n", encoding="utf-8")
        subprocess.run([
            "cmake", "-S", source, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_SYSTEM_NAME=Linux", f"-DCMAKE_SYSTEM_PROCESSOR={self.cpu}",
            f"-DCMAKE_SYSROOT={self.sysroot}", f"-DCMAKE_C_COMPILER={self.tools['gcc']}",
            f"-DCMAKE_AR={self.tools['ar']}", f"-DCMAKE_RANLIB={self.tools['ranlib']}",
            "-DCMAKE_C_ARCHIVE_CREATE=<CMAKE_AR> qcD <TARGET> <LINK_FLAGS> <OBJECTS>",
            "-DCMAKE_C_ARCHIVE_APPEND=<CMAKE_AR> qD <TARGET> <LINK_FLAGS> <OBJECTS>",
            "-DCMAKE_C_ARCHIVE_FINISH=<CMAKE_RANLIB> -D <TARGET>",
            f'-DCMAKE_C_FLAGS="-specs={specs}"', "-DCMAKE_C_FLAGS_RELEASE=" + " ".join(self.c_flags),
            "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF",
            *options,
        ], check=True)


def link_probe(prefix, build, toolchain, linkage):
    toolchain.configure(contract.ROOT / "tests/native_linux", build,
                        f"-DPACKAGE_PREFIX={prefix}", f"-DLINKAGE={linkage}")
    subprocess.run(["cmake", "--build", build], check=True)
    return build / "probe"


def write_archive(prefix, archive, manifest):
    members = manifest_members(prefix, manifest)
    root = archive.name[:-len(".tar.gz")]
    with archive.open("wb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w", format=tarfile.GNU_FORMAT) as tar:
            for path in members:
                entry = tarfile.TarInfo(root + "/" + path.relative_to(prefix).as_posix())
                if path.is_symlink():
                    entry.type = tarfile.SYMTYPE
                    entry.linkname = os.readlink(path)
                    entry.mode = 0o777
                    tar.addfile(entry)
                else:
                    entry.mode = 0o644
                    entry.size = path.stat().st_size
                    with path.open("rb") as stream:
                        tar.addfile(entry, stream)


def build_archive(work, source, archive, revision, toolchain, linkage):
    build = work / "build"
    prefix = work / "stage"
    shared = linkage == "shared"
    version = contract.SCHEMA["properties"]["version"]["const"]
    link_flags = ["-Wl,-z,defs", "-Wl,--enable-new-dtags"] if shared else []
    toolchain.configure(source, build, f"-DCMAKE_INSTALL_PREFIX={prefix}", "-DCMAKE_INSTALL_LIBDIR=lib",
                        "-DCMAKE_BUILD_WITH_INSTALL_RPATH=ON",
                        "-DCMAKE_SHARED_LINKER_FLAGS=" + " ".join(link_flags),
                        "-DBUILD_SHARED_LIBS=" + ("ON" if shared else "OFF"))
    subprocess.run(["cmake", "--build", build], check=True)
    subprocess.run(["cmake", "--install", build], check=True)
    stage_public_files(source, build, prefix, revision, version)
    probe = link_probe(prefix, work / "probe", toolchain, linkage)
    required = inspect(prefix, probe, toolchain.arch, linkage, toolchain.tools, contract.MODULES)
    manifest = dict(schema_version=1, version=version, source_sha=revision, linkage=linkage,
                    compiler_version=toolchain.version,
                    target=dict(os="linux", arch=toolchain.arch, compiler="GNU", glibc_min="2.28",
                                glibc_required=required, sysroot_id=toolchain.sysroot_id),
                    abi=dict(configuration="Release", c_standard=99, c_extensions=False, cxx_interface=17,
                             c_flags=toolchain.c_flags + (["-fPIC", "-fvisibility=hidden"] if shared else []),
                             link_flags=link_flags))
    write_archive(prefix, archive, manifest)


def check_relocated(prefix, work, toolchain, linkage):
    probe = link_probe(prefix, work, toolchain, linkage)
    required = inspect(prefix, probe, toolchain.arch, linkage, toolchain.tools, contract.MODULES)
    manifest = json.loads((prefix / contract.MANIFEST).read_text())
    if required != manifest["target"]["glibc_required"]:
        raise ValueError("relocated glibc requirements differ from the manifest")
    if toolchain.cpu == platform.machine():
        runtime = toolchain.sysroot / "lib64"
        command = [runtime / LOADERS[toolchain.arch], "--inhibit-cache", "--library-path", runtime]
        listing = tool_output(*command, "--list", probe)
        print(listing, end="", flush=True)
        loaded = dict(re.findall(r"^\s*(\S+) => (.+?) \(0x[\da-fA-F]+\)$", listing, re.MULTILINE))
        if Path(loaded.get("libc.so.6", "")).resolve() != (runtime / "libc.so.6").resolve():
            raise ValueError("the C probe must load libc from the selected sysroot")
        libraries = {Path(path).resolve() for name, path in loaded.items() if name.startswith("libopentlv_")}
        expected = {(prefix / "lib" / f"libopentlv_{module}.so").resolve()
                    for module in contract.MODULES} if linkage == "shared" else set()
        if libraries != expected:
            raise ValueError(f"{probe}: unexpected loaded OpenTLV libraries: {libraries}")
        subprocess.run([*command, probe], check=True)
        print(f"PASS {toolchain.arch} {linkage} relocated C probe using the glibc 2.28 loader", flush=True)
    else:
        print(f"{toolchain.arch} {linkage} cross-linked and inspected; native execution pending", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=("x64", "arm64"), required=True)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--toolchain", type=Path, required=True, help="prefix installed from the explicit lock")
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    for variable in ("CFLAGS", "CPPFLAGS", "LDFLAGS", "CPATH", "C_INCLUDE_PATH", "LIBRARY_PATH",
                     "GCC_EXEC_PREFIX", "COMPILER_PATH", "CMAKE_TOOLCHAIN_FILE", "LD_PRELOAD", "LD_LIBRARY_PATH"):
        if os.environ.get(variable):
            parser.error(f"unset {variable} before packaging")
    compiler = Toolchain(args.toolchain.resolve(), args.arch)
    print(f"Python {platform.python_version()}, zlib {zlib.ZLIB_RUNTIME_VERSION}", flush=True)
    subprocess.run(["cmake", "--version"], check=True)
    subprocess.run(["ninja", "--version"], check=True)
    package_pair("linux", args.arch, args.source_sha, args.output_dir.resolve(),
                 partial(build_archive, revision=args.source_sha, toolchain=compiler),
                 partial(check_relocated, toolchain=compiler))
