"""Compile the public headers, Core and Document alone, and diagnostic probes with GCC or Clang."""

import argparse
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

from check_doc_examples import code_block
from release_baseline import BASELINE, BER_SIGNATURES, DOCUMENT_SIGNATURES, FORMAT_SIGNATURES, IO_SIGNATURES, INVENTORY, RENAMES, package_headers


ROOT = Path(__file__).resolve().parents[1]
MODES = {"c99": 199901, "c11": 201112, "c17": 201710, "c23": 202311,
         "c++11": 201103, "c++14": 201402, "c++17": 201703}
ATTRIBUTES = {
    # Macro, compiler capability, diagnostic, and annotated use.
    "OPENTLV_NODISCARD": ("warn_unused_result", "unused-result",
                      "ATTR int read_value(void);\nvoid probe(void) { read_value(); }"),
    "OPENTLV_MAYBE_UNUSED": ("unused", "unused-variable",
                         "void probe(void) { ATTR int value = 1; }"),
    "OPENTLV_FALLTHROUGH": ("fallthrough", "implicit-fallthrough", """
int probe(int n) {
    switch (n) {
    case 0: ++n; ATTR;
    default: return n;
    }
}
"""),
}
UMBRELLA = "#include <opentlv/tlv.h>\n"
DOCUMENT = ("#include <opentlv/document/document.h>\n"
            "#include <opentlv/document/encode.h>\n"
            "#include <opentlv/document/import.h>\n")
# Compiled with only the Core and Document headers, in C99 and C++17.
DOCUMENT_EXAMPLES = ((ROOT / "docs" / "document.md", "Example"),
                     (ROOT / "docs" / "document-import.md", "Example"),
                     (ROOT / "docs" / "document-encode.md", "Example"))
# Reads chunks with the Tree Reader, so it compiles with every public header.
IMPORT_CHUNKS_EXAMPLE = (ROOT / "docs" / "document-import.md", "Resuming across buffers")
LANGUAGE_CONTRACT = r"""
#if OPENTLV_C99 != 199901L || OPENTLV_C11 != 201112L || \
    OPENTLV_C17 != 201710L || OPENTLV_C23 != 202311L
#error "Incorrect public C version constants"
#endif
#if OPENTLV_C_VERSION != EXPECTED_C_VERSION
#error "Incorrect active language detection"
#endif
#if OPENTLV_HAS_C11 != (EXPECTED_C_VERSION >= OPENTLV_C11) || \
    OPENTLV_HAS_C17 != (EXPECTED_C_VERSION >= OPENTLV_C17) || \
    OPENTLV_HAS_C23 != (EXPECTED_C_VERSION >= OPENTLV_C23)
#error "Incorrect C feature detection"
#endif
OPENTLV_NODISCARD int probe(void);
OPENTLV_STATIC_ASSERT(OPENTLV_C_VERSION >= OPENTLV_C99, "C version");
"""
EMPTY_FALLBACK = """
#include <opentlv/core/compiler.h>
#undef OPENTLV_HAS_ATTRIBUTE
#define OPENTLV_HAS_ATTRIBUTE(x) 0
#include <opentlv/core/attributes.h>
#define SPELL_IMPL(x) #x
#define SPELL(x) SPELL_IMPL(x)
typedef char check_empty[sizeof(SPELL(OPENTLV_NODISCARD) SPELL(OPENTLV_MAYBE_UNUSED)
                                SPELL(OPENTLV_FALLTHROUGH)) == 1 ? 1 : -1];
"""


def check_mode(build, core_build, io_build, document_build, headers, compiler, mode, version, clang_cl):
    cpp = mode.startswith("c++")
    filename = "check.cpp" if cpp else "check.c"

    def compile_file(directory, source_file, *flags):
        options = ["-std=" + mode_flag, "-pedantic-errors", "-Wall", "-Wextra", "-Werror", *flags]
        if clang_cl:
            command = [compiler, "/nologo", "/Iinclude", "/c", source_file]
            command.extend("/clang:" + option for option in options)
        else:
            command = [compiler, *options, "-Iinclude", "-c", source_file]
        return subprocess.run(
            command, cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, errors="replace", env={**os.environ, "LC_ALL": "C"},
        )

    def compile_source(source, *flags, directory=build):
        (directory / filename).write_text(source.rstrip() + "\n", encoding="utf-8")
        return compile_file(directory, filename, *flags)

    # An optional mode is skipped only for a rejected -std option or a draft
    # language version. Errors in OpenTLV headers always fail the check.
    language_version = "__cplusplus" if cpp else "__STDC_VERSION__"
    mode_probe = f"""
#if {language_version} != {version}L
#error TEST_MODE_UNAVAILABLE
#endif
int probe(void);
"""
    for mode_flag in ([mode, "c2x"] if mode == "c23" else [mode]):
        result = compile_source(mode_probe)
        if result.returncode == 0:
            break
        unsupported = "TEST_MODE_UNAVAILABLE" in result.stdout or (
            "-std=" + mode_flag in result.stdout and
            any(word in result.stdout.lower() for word in ("invalid", "unrecognized", "unknown")))
        if not unsupported or mode in ("c99", "c++17"):
            raise SystemExit(f"{mode} compiler probe failed\n{result.stdout}")
    else:
        print(f"SKIP {mode}: compiler does not provide the final language mode")
        return

    def expect(label, source, *flags, diagnostic=None, directory=build):
        result = compile_source(source, *flags, directory=directory)
        if diagnostic is None:
            passed = result.returncode == 0
        else:
            passed = result.returncode != 0 and all(word in result.stdout for word in diagnostic)
        if not passed:
            expected = "success" if diagnostic is None else "an error containing " + ", ".join(diagnostic)
            raise SystemExit(f"{mode} failed {label}: expected {expected}\n{result.stdout}")

    if mode in ("c++11", "c++14"):
        expect("C++ umbrella minimum standard", "#include <opentlv/tlv.hpp>",
               diagnostic=("requires C++17",))
        print(f"PASS {mode}: C++ umbrella requires C++17")
        return

    for header in headers:
        if header.startswith("opentlv/core/"):
            directory = core_build
        elif header.startswith("opentlv/document/"):
            directory = document_build
        else:
            directory = io_build
        expect(header, f"#include <{header}>\n" * 2 + "int probe(void);\n", directory=directory)
    if mode in ("c99", "c++17"):
        language, heading = (("c", "Decode a Fixed element in C99") if mode == "c99" else
                             ("cpp", "Bind a C++17 policy"))
        expect("generic Core example", code_block(ROOT / "docs" / "format-core.md", heading, language),
               directory=core_build)
    if mode == "c++17":
        example = code_block(ROOT / "docs" / "document-cpp.md",
                             "Acquiring and replacing a document", "cpp")
        expect("Document owner without exceptions", example, "-fno-exceptions",
               directory=document_build)
        for helper in ("structure_access", "diagnostic_access"):
            expect(f"{helper} outside the public namespace",
                   f"#include <opentlv/tlv.hpp>\nusing probe = opentlv::{helper};",
                   diagnostic=(helper,))
    if mode in ("c99", "c++17"):
        for document, heading in DOCUMENT_EXAMPLES:
            expect(f"{document.name} example", code_block(document, heading, "c"),
                   directory=document_build)
        expect("document-import.md chunked example", code_block(*IMPORT_CHUNKS_EXAMPLE, "c"))
    c_version = 199901 if cpp else version
    contract = UMBRELLA + f"#define EXPECTED_C_VERSION {c_version}L\n" + LANGUAGE_CONTRACT
    if clang_cl:
        contract += "#if !defined(_MSC_VER) || !defined(_WIN32)\n#error Expected MSVC target\n#endif\n"
    expect("umbrella", contract)

    assertion_header = "#include <opentlv/core/attributes.h>\n"
    layout = code_block(ROOT / "docs" / "compiler-portability.md", "Workspace layout assertion", "c")
    expect("workspace layout assertion", layout, directory=core_build)
    assertion = 'OPENTLV_STATIC_ASSERT(-1, "nonzero");'
    for header in ("first.h", "second.h"):
        (build / header).write_text(assertion_header + assertion + "\n", encoding="utf-8")
    expect("repeated assertions", '#include "first.h"\n#include "second.h"\n'
           + f"void probe(void) {{ {assertion} {assertion} }}")
    expect("assertion predefinition", "#define OPENTLV_STATIC_ASSERT\n" + assertion_header,
           diagnostic=("OpenTLV reserves", "OPENTLV_STATIC_ASSERT"))
    expect("false assertion", assertion_header + 'OPENTLV_STATIC_ASSERT(0, "false assertion");',
           diagnostic=("negative" if mode == "c99" else "false assertion",))
    expect("nonconstant block assertion", assertion_header + """
void probe(int value) {
    (void)value;
    OPENTLV_STATIC_ASSERT(value, "nonconstant assertion");
}
""", diagnostic=("variably modified" if mode == "c99" else "constant",))

    if mode == "c99":
        expect("empty attribute fallback", EMPTY_FALLBACK)
        # Released signatures must still compile, under their reviewed names,
        # beside the current inventory.
        for baseline in (BASELINE, INVENTORY):
            signatures = (UMBRELLA + DOCUMENT +
                          "#define OPENTLV_ABI_FUNCTION(R, N, A) R (*probe_##N) A = &N;\n")
            if baseline == BASELINE:
                signatures += RENAMES.read_text(encoding="utf-8")
            for module in ("core", "io", "document"):
                inventory = baseline / f"{module}.h"
                if inventory.exists():
                    signatures += inventory.read_text(encoding="utf-8")
            if baseline == INVENTORY:
                signatures += FORMAT_SIGNATURES.read_text(encoding="utf-8")
                signatures += BER_SIGNATURES.read_text(encoding="utf-8")
                signatures += DOCUMENT_SIGNATURES.read_text(encoding="utf-8")
                signatures += IO_SIGNATURES.read_text(encoding="utf-8")
            expect(f"{baseline.name} C function pointer types", signatures)
        # Copy only the modules available at each dependency boundary.
        for module, headers_build, modules in (("core", core_build, ("core",)),
                                               ("io", io_build, ("core", "io")),
                                               ("document", build, ("core", "document"))):
            source_build = headers_build.parent / f"{module}-implementation"
            for dependency in modules:
                shutil.copytree(ROOT / "src" / dependency, source_build / "src" / dependency)
            shutil.copytree(headers_build / "include", source_build / "include")
            for path in sorted((source_build / "src" / module).rglob("*.c")):
                relative = path.relative_to(source_build).as_posix()
                result = compile_file(source_build, relative)
                if result.returncode:
                    raise SystemExit(f"{mode} failed {relative} in isolation\n{result.stdout}")
        print("PASS c99: Core compiles alone, IO without Document, and Document without private IO sources")

    for macro, (attribute, warning, use) in ATTRIBUTES.items():
        if mode in ("c99", "c++17"):
            expect(
                macro + " predefinition", f"#define {macro}\n" + UMBRELLA + "int probe(void);\n",
                diagnostic=("OpenTLV reserves", macro),
            )

        # Before standard attributes, the header uses compiler feature detection.
        # Probe the compiler independently so an accidental empty macro fails.
        if mode not in ("c23", "c++17"):
            capability = f"""
#ifndef __has_attribute
#define __has_attribute(x) 0
#endif
#if !__has_attribute({attribute})
#error TEST_NO_ATTRIBUTE
#endif
int probe(void);
"""
            result = compile_source(capability)
            if result.returncode:
                if "TEST_NO_ATTRIBUTE" not in result.stdout:
                    raise SystemExit(f"{mode} failed {attribute} detection\n{result.stdout}")
                print(f"SKIP {mode} {macro} diagnostic: no compiler attribute")
                continue

        warning_flag = "-Werror=" + warning
        adds_warning = macro == "OPENTLV_NODISCARD"
        expect(macro + " control", UMBRELLA + use.replace("ATTR", ""), warning_flag,
               diagnostic=None if adds_warning else (warning,))
        expect(macro, UMBRELLA + use.replace("ATTR", macro), warning_flag,
               diagnostic=(warning,) if adds_warning else None)

    print(f"PASS {mode}: {len(headers)} package headers, attributes and static assertions")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang-cl", metavar="COMPILER",
                        help="use clang-cl with the Windows MSVC target")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        build = Path(directory) / "public"
        core_build = Path(directory) / "core"
        io_build = Path(directory) / "io"
        document_build = Path(directory) / "document"
        include = build / "include"
        shutil.copytree(ROOT / "include" / "opentlv", include / "opentlv")
        shutil.copytree(include / "opentlv" / "core", core_build / "include" / "opentlv" / "core")
        # IO and the umbrella headers expose only Core and IO.
        shutil.copytree(include, io_build / "include", ignore=shutil.ignore_patterns("document"))
        # Document headers must compile without IO.
        for module in ("core", "document"):
            shutil.copytree(include / "opentlv" / module,
                            document_build / "include" / "opentlv" / module)
        headers = package_headers(include)
        c_headers = [header for header in headers if header.endswith(".h")]
        for mode, version in MODES.items():
            variable, default = ("CXX", "c++") if mode.startswith("c++") else ("CC", "cc")
            compiler = os.environ.get(variable, default)
            check_mode(build, core_build, io_build, document_build,
                       headers if mode == "c++17" else c_headers,
                       args.clang_cl or compiler, mode, version, bool(args.clang_cl))


if __name__ == "__main__":
    main()
