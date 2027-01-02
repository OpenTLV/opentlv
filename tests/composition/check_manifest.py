"""Exercise the public CMake target and verify its JSON with an independent reader."""

import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from check_pair import check_pair


ROOT = Path(__file__).resolve().parents[2]
REVISION = "1234567890abcdef" * 2 + "12345678"
OUTPUTS = ("opentlv.h", "opentlv.c", "opentlv.hpp")
MODULES = {
    "core": ([], []),
    "ber": (["core"], []),
    "io": (["core"], []),
    "format_io": (["core"], []),
    "document": (["core"], ["io", "format_io"]),
}


def run(args, error=None):
    proc = subprocess.run(args, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if error is None and proc.returncode:
        raise AssertionError(proc.stdout)
    if error is not None and (not proc.returncode or error not in proc.stdout):
        raise AssertionError(f"Expected failure containing {error!r}\n{proc.stdout}")


def copy_sources(dest, newline):
    for directory in ("src", "include", "cmake"):
        shutil.copytree(ROOT / directory, dest / directory)
    shutil.copyfile(ROOT / "LICENSE", dest / "LICENSE")
    shutil.copyfile(ROOT / "CMakeLists.txt", dest / "CMakeLists.txt")
    for path in dest.rglob("*"):
        if path.is_file():
            path.write_bytes(path.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", newline))


def configure(cmake, source, build, selection="", options=(), error=None):
    run([cmake, "-S", source, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
         f"-DOPENTLV_AMALGAMATION_REVISION={REVISION}",
         f"-DOPENTLV_AMALGAMATION_TARGETS={selection}", *options], error)


def generate(cmake, build, error=None):
    run([cmake, "--build", build, "--config", "Release", "--target", "opentlv_amalgamation"], error)
    return build / "amalgamation/Release/opentlv-amalgamation.json"


def verify(path, source, build, requested, resolved, revision=REVISION):
    raw = path.read_bytes()
    assert b"\r" not in raw
    manifest = json.loads(raw)
    assert manifest["schema_version"] == 1 and manifest["revision"] == revision
    assert manifest["library_version"] and manifest["configuration"] == "Release"
    assert manifest["requested"] == sorted(requested) and manifest["resolved"] == resolved
    modules = manifest["modules"]
    assert [entry["name"] for entry in modules] == resolved
    for entry in modules:
        name = entry["name"]
        assert (entry["public_dependencies"], entry["private_dependencies"]) == MODULES[name]
        assert entry["expose_api"] == (name == "core" or name in requested)
        if name == "format_io":
            assert "OPENTLV_LINKED_FORMAT_IO" in entry["interface_compile_definitions"]
    paths = set()
    for entry in manifest["inputs"]:
        name = entry["path"]
        assert name not in paths and "\\" not in name
        assert not Path(name).is_absolute() and ".." not in Path(name).parts
        paths.add(name)
        assert entry["module"] in resolved
        root = {"source": source, "build": build}[entry["origin"]]
        data = (root / name).read_bytes().replace(b"\r\n", b"\n")
        assert hashlib.sha256(data).hexdigest() == entry["sha256"], name
    if set(resolved) == set(MODULES):
        expected = {p.relative_to(source).as_posix() for d in ("src", "include")
                    for p in (source / d).rglob("*") if p.is_file()}
        assert paths == expected - {"include/opentlv/tlv.h", "include/opentlv/tlv.hpp"}
    return raw


def check(cmake, options, work):
    source, build = work / "LF source", work / "first build"
    copy_sources(source, b"\n")
    for selection, resolved in [
        ("", list(MODULES)),
        ("core", ["core"]),
        ("OpenTLV::io", ["core", "io"]),
        ("format_io", ["core", "format_io"]),
        ("ber", ["core", "ber"]),
        ("document", ["core", "io", "format_io", "document"]),
        ("format_io;OpenTLV::ber;ber", ["core", "ber", "format_io"]),
    ]:
        configure(cmake, source, build, selection, options)
        path = generate(cmake, build)
        requested = ({s.split("::")[-1] for s in selection.split(";")} if selection else set(MODULES))
        check_pair(cmake, path, work, options)
        expected_files = [path.with_name(f).read_bytes() for f in OUTPUTS]
        expected_bytes = verify(path, source, build, requested, resolved)

    other, second = work / "CRLF source", work / "second build"
    copy_sources(other, b"\r\n")
    configure(cmake, other, second, "ber;format_io", options)
    second_path = generate(cmake, second)
    assert second_path.read_bytes() == expected_bytes
    assert [second_path.with_name(f).read_bytes() for f in OUTPUTS] == expected_files

    configure(cmake, other, second, "", [*options, "-DBUILD_SHARED_LIBS=ON"])
    check_pair(cmake, generate(cmake, second), work, options)

    header = source / "include/opentlv/core/format.h"
    saved = header.read_bytes()
    for directive, diagnostic in [
        (b'#include <external.h>', "not a standard C99 header"),
        (b'#include <opentlv/absent.h>', "unresolved project include"),
        (b'// /*\n#include <opentlv/absent.h>\n// */', "unresolved project include"),
        (b'#include "opentlv/core/formats/ber.h"', "undeclared dependency"),
    ]:
        header.write_bytes(saved + b"\n" + directive + b"\n")
        generate(cmake, build, diagnostic)
        assert [path.with_name(f).read_bytes() for f in OUTPUTS] == expected_files
        assert path.read_bytes() == expected_bytes
    header.write_bytes(saved)
    wrapper = source / "include/opentlv/core/format.hpp"
    saved_wrapper = wrapper.read_bytes()
    wrapper.write_bytes(saved_wrapper + b"\n#include <vendor.hpp>\n")
    generate(cmake, build, "standard C++17")
    assert [path.with_name(f).read_bytes() for f in OUTPUTS] == expected_files
    wrapper.write_bytes(saved_wrapper)
    header.unlink()
    generate(cmake, build, "Missing or out-of-tree input")
    header.write_bytes(saved)

    configure(cmake, source, build, "unknown", options, "Unknown amalgamation target")
    registry = source / "cmake/modules.cmake"
    saved_registry = registry.read_bytes()
    for link, diagnostic in [("opentlv_missing", "unregistered target"),
                             ("opentlv_ber", "dependency cycle")]:
        registry.write_bytes(saved_registry + f"\ntarget_link_libraries(opentlv_core PRIVATE {link})\n".encode())
        configure(cmake, source, build, "ber", options, diagnostic)
        assert path.read_bytes() == expected_bytes
    registry.write_bytes(saved_registry)

    # Generate a header only at build time. Its digest and logical path must
    # refer to the binary-tree copy even in a checkout with no Git metadata.
    registry.write_bytes(saved_registry + b'''
set(header "${CMAKE_CURRENT_BINARY_DIR}/include/generated.h")
add_custom_command(OUTPUT "${header}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/include"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/seed.h" "${header}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/seed.h" VERBATIM)
set_property(TARGET opentlv_core APPEND PROPERTY OPENTLV_PUBLIC_HEADERS "${header}" include/generated_consumer.hpp)
target_compile_definitions(opentlv_core PUBLIC TEST_COMPOSITION_VALUE=17)
''')
    (source / "include/generated_consumer.hpp").write_bytes(
        b'#include "generated.h"\n#include <array>\nusing buffer = std::array<int, 3>;\n')
    (source / "seed.h").write_bytes(b'''/* configured header */
#ifdef __cplusplus
static const char message[] = R"example(
#include <opentlv/literal.h>
)example";
#endif
''')
    # Exercise logical directive offsets after a raw literal. Both the
    # continuation in ordinary C text and the trailing comment must survive.
    continuation = b"\\\n"
    with (source / "seed.h").open("ab") as seed:
        seed.write(b"#define TEST_SUM (1 + " + continuation + b"2)\n")
        seed.write(b'#inc' + continuation + b'lude /* split */ "opentlv/core/size.h" /* after */\n')
    configure(cmake, source, build, "core", [*options, "-DBUILD_SHARED_LIBS=ON"])
    manifest_path = generate(cmake, build)
    verify(manifest_path, source, build, {"core"}, ["core"])
    manifest = json.loads(manifest_path.read_bytes())
    header = manifest_path.with_name("opentlv.h").read_bytes()
    assert b"#define TEST_SUM (1 + " + continuation + b"2)" in header
    assert b"/* after */" in header and b"/* split */" not in header
    assert b'#include <opentlv/literal.h>\n)example"' in header
    for name in ("opentlv.h", "opentlv.c"):
        assert b"#define TEST_COMPOSITION_VALUE 17" in manifest_path.with_name(name).read_bytes()
    wrapper = manifest_path.with_name("opentlv.hpp").read_bytes()
    assert b"using buffer = std::array<int, 3>;" in wrapper
    assert b'#include "opentlv.h"' in wrapper and b"generated.h" not in wrapper
    assert b"/* configured header */" not in wrapper
    assert manifest["options"]["build_shared_libs"]
    assert any(i["path"] == "include/generated.h" and i["origin"] == "build" for i in manifest["inputs"])


if __name__ == "__main__":
    # MSBuild excludes the system temporary directory from file tracking.
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as work:
        check(sys.argv[1], sys.argv[3:], Path(work).resolve())
