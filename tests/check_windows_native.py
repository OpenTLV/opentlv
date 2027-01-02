"""Inspect the installed Windows libraries and exercise imports from the extracted ZIP."""

import os
from pathlib import Path
import re
import subprocess

from check_symbols import expected_symbols, msvc_symbols, tool_output

ROOT = Path(__file__).resolve().parents[1]


def machine_headers(library, headers, arch):
    # Short COFF imports and ordinary COFF members have different dumpbin headings.
    values = re.findall(r"^\s*([0-9A-F]+) machine \(|^\s*Machine\s*:\s*([0-9A-F]+) \(",
                        headers, re.MULTILINE)
    machines = [regular or short for regular, short in values]
    expected = "8664" if arch == "x64" else "14C"
    if not machines or set(machines) != {expected}:
        raise ValueError(f"{library.name}: expected machine {expected}, found {set(machines)}")
    if library.suffix == ".dll":
        magic = "20B" if arch == "x64" else "10B"
        if not re.search(rf"^\s*{magic} magic #", headers, re.MULTILINE):
            raise ValueError(f"{library.name}: incorrect PE optional header")
    return len(machines)


def dependencies(dumpbin, image, packaged):
    output = tool_output(dumpbin, "/nologo", "/dependents", image)
    names = set(re.findall(r"^\s+([^\s]+\.dll)\s*$", output.lower(), re.MULTILINE))
    runtime = r"(?:kernel32|vcruntime140(?:_1)?|msvcp140(?:_\d+)?|api-ms-win-crt-[\w-]+|ucrtbase)\.dll"
    unexpected = {name for name in names - packaged if not re.fullmatch(runtime, name)}
    if not names or unexpected:
        raise ValueError(f"{image.name}: unexpected runtime dependencies {sorted(unexpected or names)}")
    print(f"{image.name} imports {', '.join(sorted(names))}", flush=True)
    return names & packaged


def inspect_libraries(prefix, compiler, arch, linkage, modules):
    dumpbin = compiler.with_name("dumpbin.exe")
    shared = linkage == "shared"
    dlls = {f"opentlv_{module}.dll" for module in modules}
    for module in modules:
        lib = prefix / "lib" / f"opentlv_{module}.lib"
        headers = tool_output(dumpbin, "/nologo", "/headers", lib)
        members = machine_headers(lib, headers, arch)
        expected = expected_symbols(module)
        binary = lib
        if shared:
            binary = prefix / "bin" / lib.with_suffix(".dll").name
            machine_headers(binary, tool_output(dumpbin, "/nologo", "/headers", binary), arch)
            names = re.findall(r"^\s*DLL name\s*:\s*(\S+)", headers, re.MULTILINE)
            spelling = "_" if arch == "x86" else ""
            symbols = re.findall(r"^\s*Symbol name\s*:\s*" + spelling + r"(\w+)$", headers, re.MULTILINE)
            if set(names) != {binary.name} or len(names) != len(expected) or set(symbols) != expected:
                raise ValueError(f"{lib.name}: import records do not match {binary.name}")
            index = tool_output(dumpbin, "/nologo", "/linkermember:1", lib)
            prefix_symbol = "__imp__" if arch == "x86" else "__imp_"
            imports = set(re.findall(r"^\s*[0-9A-F]+\s+" + prefix_symbol + r"(\w+)$", index, re.MULTILINE))
            if imports != expected:
                raise ValueError(f"{lib.name}: import index differs from the {module} API")
            dependencies(dumpbin, binary, dlls)
        else:
            directives = tool_output(dumpbin, "/nologo", "/directives", lib)
            default_libs = re.findall(r'/DEFAULTLIB:"?([\w.]+)', directives.upper())
            if default_libs.count("MSVCRT") != members or set(default_libs) - {"MSVCRT", "OLDNAMES"}:
                raise ValueError(f"{lib.name}: expected release /MD directives for every static object")
            symbols = tool_output(dumpbin, "/nologo", "/symbols", lib)
            if re.search(r"__imp__?opentlv_", symbols):
                raise ValueError(f"{lib.name}: static object imports an OpenTLV DLL symbol")
        actual = msvc_symbols(binary, compiler.with_name("link.exe"), shared)
        if actual != expected:
            raise ValueError(f"{binary.name}: missing {sorted(expected - actual)}, extra {sorted(actual - expected)}")
        print(f"{lib.name}: {arch}, {members} COFF members, {len(expected)} API symbols", flush=True)


def check_relocated(prefix, work, compiler, linkage, modules):
    common = ["-G", "Ninja Multi-Config", "-DCMAKE_CONFIGURATION_TYPES=Release",
              "-DCMAKE_TRY_COMPILE_CONFIGURATION=Release", "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF",
              "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF"]
    subprocess.run(["cmake", "-S", ROOT / "tests/native_windows", "-B", work / "imports",
                    *common, f"-DCMAKE_C_COMPILER={compiler}", f"-DPACKAGE_PREFIX={prefix.as_posix()}",
                    f"-DLINKAGE={linkage}"], check=True)

    shared = linkage == "shared"
    dlls = {f"opentlv_{module}.dll" for module in modules} if shared else set()
    env = {**os.environ, "PATH": str(prefix / "bin") + os.pathsep + os.environ["PATH"]}
    for example in ("c99", "cpp17"):
        build = work / example
        source = prefix / "share/OpenTLV/examples" / example
        lang = "C" if example == "c99" else "CXX"
        subprocess.run(["cmake", "-S", source, "-B", build, *common,
                        f"-DCMAKE_{lang}_COMPILER={compiler}", f"-DCMAKE_PREFIX_PATH={prefix}"], check=True)
        cache = (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
        if f"OpenTLV_DIR:PATH={prefix.as_posix()}/lib/cmake/OpenTLV" not in cache:
            raise ValueError(f"{example}: CMake selected a package outside the extracted ZIP")
        subprocess.run(["cmake", "--build", build, "--config", "Release"], check=True)
        imports = dependencies(compiler.with_name("dumpbin.exe"), build / "Release/example.exe", dlls)
        if shared and not imports:
            raise ValueError(f"{example}: shared consumer has no OpenTLV imports")
        subprocess.run(["ctest", "-C", "Release", "--output-on-failure"], cwd=build, env=env, check=True)
