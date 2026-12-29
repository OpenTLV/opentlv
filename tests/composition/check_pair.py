"""Compile and run the generated C99 and C++17 distribution in an independent consumer project."""

import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_symbols import expected_symbols, mingw_exports, msvc_symbols, nm_symbols, tool_output

TESTS = Path(__file__).resolve().parents[1]


def check_pair(cmake, manifest_path, work, options):
    manifest = json.loads(manifest_path.read_bytes())
    resolved = manifest["resolved"]
    exposed = {module["name"] for module in manifest["modules"] if module["expose_api"]}
    shared = manifest["options"]["build_shared_libs"]
    stage = work / ("shared consumer" if shared else "static consumer")
    stage.mkdir(exist_ok=True)
    license_text = (TESTS.parent / "LICENSE").read_bytes().replace(b"\r\n", b"\n")
    for name in ("opentlv.h", "opentlv.c", "opentlv.hpp"):
        shutil.copyfile(manifest_path.with_name(name), stage / name)
        data = (stage / name).read_bytes()
        assert b"\r" not in data and license_text in data
        assert not re.search(rb'^\s*#\s*include\s*[<"](?:opentlv/|internal/|\.\./)', data, re.M)

    for suffix in (".h", ".hpp"):
        header = (stage / ("opentlv" + suffix)).read_text(encoding="utf-8")
        sections = set(re.findall(r"^/\* ((?:include|src)/[^*\n]+) \*/$", header, re.M))
        allowed = {item["path"] for item in manifest["inputs"] if item["module"] in exposed
                   and item["role"] in ("public", "detail") and item["path"].endswith(suffix)}
        roots = {item["path"] for item in manifest["inputs"]
                 if item["role"] == "public" and item["path"] in allowed}
        assert roots <= sections <= allowed, (roots - sections, sections - allowed)
        assert "include/opentlv/io/detail/format_io.h" not in sections

    # Compile the same behavioral assertions as a modular caller. Only the
    # include spelling changes; each executable links the single C object.
    cases = ["core/format_arguments.c"]
    if "ber" in exposed:
        cases.append("core/ber_fields.c")
    if "document" in exposed:
        cases.append("package/document.c")
    if "format_io" in exposed:
        cases.append("package/format_io.c")
    if {"ber", "document"} <= exposed:
        cases.append("integration/ber_document.c")
    for case in cases:
        source = (TESTS / case).read_text(encoding="utf-8")
        (stage / Path(case).name).write_text(
            re.sub(r'#include <opentlv/[^>]+>', '#include "opentlv.h"', source), encoding="utf-8")

    for filename in ("wrappers.cpp", "wrapper_peer.cpp", "cursor_address.c"):
        shutil.copyfile(TESTS / "composition" / filename, stage / filename)
    if "document" in exposed:
        document = (TESTS / "package/document.cpp").read_text(encoding="utf-8")
        (stage / "document.cpp").write_text(
            document.replace("<opentlv/document/document.hpp>", '"opentlv.hpp"'), encoding="utf-8")

    shutil.copyfile(TESTS / "strict_compile_options.cmake", stage / "strict_compile_options.cmake")
    shutil.copyfile(TESTS / "composition/consumer.cmake", stage / "CMakeLists.txt")
    build = stage / "build"
    programs = ";".join(Path(case).stem for case in cases)
    subprocess.run([cmake, "-S", stage, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                    f"-Dprograms={programs}", f"-Dexposed={';'.join(sorted(exposed))}", f"-DBUILD_SHARED_LIBS={int(shared)}", *options], check=True)
    subprocess.run([cmake, "--build", build, "--config", "Release", "--target", "verify"], check=True)

    system, library, linker, nm, objdump = (build / "symbols-Release.txt").read_text().splitlines()
    library = Path(library)
    if system == "Windows" and Path(linker).name.lower() == "link.exe":
        actual = msvc_symbols(library, linker, shared)
    elif system == "Windows" and shared:
        actual = mingw_exports(library, objdump)
    elif system in ("Linux", "Windows"):
        actual = nm_symbols(library, nm, shared, objdump)
        if system == "Windows" and "file format pe-i386" in tool_output(objdump, "-f", library):
            actual = {name[1:] if name.startswith("_") else name for name in actual}
    else:
        return
    if system == "Linux":
        cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
        if re.search(r"-fsanitize=[\w,-]*\baddress\b", cache):
            # ELF AddressSanitizer objects register their globals with a
            # common symbol. The shared linker publishes the section bounds.
            runtime = ({"__start_asan_globals (D)", "__stop_asan_globals (D)"} if shared
                       else {"___asan_globals_registered (C)"})
            actual -= runtime
    expected = set().union(*(expected_symbols(module) for module in resolved))
    assert actual == expected, (sorted(expected - actual), sorted(actual - expected))
