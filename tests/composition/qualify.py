"""Qualify direct GCC consumers and measure equivalent static Linux ELF builds."""

import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

from check_pair import TESTS, copy_consumer
from check_symbols import expected_symbols, nm_symbols


ROOT = TESTS.parent
HERE = TESTS / "composition"
OUTPUTS = ("opentlv.c", "opentlv.h", "opentlv.hpp")
WORKLOADS = {
    "core": HERE / "frame.c",
    "ber": HERE / "frame.c",
    "io": ROOT / "examples/tree.c",
    "format_io": TESTS / "package/format_io.c",
    "ber;format_io": ROOT / "examples/ber.c",
    "document": ROOT / "examples/document.c",
    "full": HERE / "document_edit.c",
}
BASE = ["-Os", "-DNDEBUG"]
PROFILES = {
    "base": ([], []),
    "gc": (["-ffunction-sections", "-fdata-sections"], ["-Wl,--gc-sections"]),
    "lto": (["-flto"], []),
    "gc+lto": (["-ffunction-sections", "-fdata-sections", "-flto"], ["-Wl,--gc-sections"]),
}


def run(args, cwd=None, env=None, input_text=None):
    proc = subprocess.run(args, cwd=cwd, env=env, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, input=input_text)
    if proc.returncode:
        raise RuntimeError(f"{shlex.join(map(str, args))}\n{proc.stdout}")
    return proc.stdout


def configure(build, cc, flags, selection="full", options=()):
    targets = "" if selection == "full" else selection
    run(["cmake", "-S", ROOT, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         f"-DCMAKE_C_COMPILER={cc}", "-DCMAKE_C_FLAGS=", f"-DCMAKE_C_FLAGS_RELEASE={' '.join(flags)}",
         "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF", "-DBUILD_SHARED_LIBS=OFF",
         f"-DOPENTLV_AMALGAMATION_TARGETS={targets}", *options])


def libraries(build, manifest):
    # Static archives resolve undefined references from left to right.
    return [build / f"libopentlv_{name}.a" for name in reversed(manifest["resolved"])]


def defines(manifest):
    return ["-DTEST_" + m["name"].upper() for m in manifest["modules"] if m["expose_api"]]


def modular_includes(manifest):
    return [f"-I{ROOT / 'include'}",
            *["-D" + d for m in manifest["modules"] if m["expose_api"]
              for d in m["interface_compile_definitions"]]]


def prepare(build, work, selection, cc):
    configure(build, cc, BASE, selection)
    run(["cmake", "--build", build, "--target", "opentlv_amalgamation"])
    published = build / "amalgamation/Release"
    manifest = json.loads((published / "opentlv-amalgamation.json").read_bytes())
    stage = work / selection.replace(";", "-")
    stage.mkdir()
    for name in OUTPUTS:
        shutil.copyfile(published / name, stage / name)
    copy_consumer(WORKLOADS[selection], stage / "main.c")
    for name in ("wrappers.cpp", "wrapper_peer.cpp"):
        copy_consumer(HERE / name, stage / name)
    if "-DTEST_FORMAT_IO" in defines(manifest):
        copy_consumer(HERE / "cursor_address.c", stage / "cursor_address.c")
    (stage / "standalone.sh").write_bytes((HERE / "standalone.sh").read_bytes().replace(b"\r\n", b"\n"))
    return stage, manifest


def direct_consumers(stage, manifest, tool_bin):
    # Only the compiler drivers and assembler/linker are visible on PATH.
    # Neither the source include directory nor package search paths are passed.
    env = {"LC_ALL": "C", "PATH": str(tool_bin)}
    output = run(["/bin/sh", "standalone.sh", *defines(manifest)], stage, env)
    for source in [*stage.glob("*.cpp"), *stage.glob("*.c")]:
        dependency = source.with_suffix(".d")
        files = shlex.split(dependency.read_text().replace("\\\n", " ").split(":", 1)[1])
        used = {p for p in map(Path, files) if "opentlv" in p.parts or p.name in OUTPUTS}
        expected = {Path("opentlv.h")}
        if source.suffix == ".cpp":
            expected.add(Path("opentlv.hpp"))
        if source.name == "opentlv.c":
            expected.add(Path("opentlv.c"))
        if used != expected:
            raise ValueError(f"{source.name}: unexpected OpenTLV dependencies {used ^ expected}")
    return output


def compare_behavior(selection, stage, manifest, build, cc, cxx, standalone_output):
    modules = libraries(build, manifest)
    flags = defines(manifest)
    includes = modular_includes(manifest)
    obj = stage / "opentlv.o"
    actual = nm_symbols(obj, "nm", False, "objdump")
    expected = set().union(*(expected_symbols(m) for m in manifest["resolved"]))
    if actual != expected:
        raise ValueError(f"{selection}: symbol differences {actual ^ expected}")
    run([cc, "-std=c99", *BASE, *flags, *includes, WORKLOADS[selection], *modules,
         "-o", "modular"], stage)
    if run(["./modular"], stage) != standalone_output:
        raise ValueError(f"{selection}: standalone and modular workload outputs differ")

    # Run the identical workload against each implementation with heap calls
    # intercepted at the final link. Keep instrumentation out of size reports.
    traces = []
    for source, headers, implementation in [(WORKLOADS[selection], includes, modules),
                                            ("main.c", [], [obj])]:
        run([cc, "-std=c99", *BASE, *flags, *headers, "-Dmain=exercise", "-DTRACK_HEAP",
             "-c", source, "-o", "exercise.o"], stage)
        run([cc, "-std=c99", *BASE, *flags, HERE / "heap_probe.c", "exercise.o", *implementation,
             "-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free", "-o", "heap"], stage)
        traces.append(run(["./heap"], stage))
    if traces[0] != traces[1]:
        raise ValueError(f"{selection}: heap or behavior mismatch {traces}")

    if selection == "full":
        # Both objects are deliberately forced into the link. Failure must be
        # a duplicate OpenTLV definition after the one-copy control succeeded.
        bad = subprocess.run([cc, "main.o", obj, "-Wl,--whole-archive", build / "libopentlv_core.a",
                              "-Wl,--no-whole-archive", "-o", "duplicate"], cwd=stage,
                             capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"))
        if not bad.returncode or not any("multiple definition" in line and "opentlv_" in line
                                         for line in bad.stderr.splitlines()):
            raise ValueError(f"duplicate implementation control: {bad.stderr}")

        # Read and re-emit mixed-form nested BER through the generic cursors.
        source = ROOT / "examples/ber.cpp"
        copy_consumer(source, stage / "nested.cpp")
        for path, headers, impl in [(source, includes, modules), ("nested.cpp", [], [obj])]:
            run([cxx, "-std=c++17", *BASE, *headers, path, *impl, "-o", "nested"], stage)
            run(["./nested"], stage)
    print(f"{selection}: {len(actual)} symbols; {traces[0].strip()}", flush=True)
    return {"symbols": len(actual), "observations": traces[0].splitlines()}


def measure(selection, stage, manifest, build, cc, flags, link):
    records = {}
    objects = [p for m in manifest["resolved"]
               for p in (build / "CMakeFiles" / f"opentlv_{m}.dir").rglob("*.o")]
    sources = [i for i in manifest["inputs"] if i["role"] == "source"]
    if len(objects) != len(sources):
        raise ValueError(f"{selection}: {len(objects)} modular objects for {len(sources)} sources")
    client_seed = ["-frandom-seed=consumer"] if "-flto" in flags else []
    if "-flto" in flags:
        # GCC records the working directory in compressed LTO source locations.
        # Resolve local includes in the stage, then compile from a stable directory.
        source = run([cc, "-std=c99", *flags, "-E", "opentlv.c"], stage)
        run([cc, "-std=c99", *flags, "-frandom-seed=opentlv.c", "-x", "cpp-output",
             "-c", "-", "-o", stage / "pair.o"], cwd="/", input_text=source)
    else:
        run([cc, "-std=c99", *flags, "-c", "opentlv.c", "-o", "pair.o"], stage)
    for name, consumer, headers, implementation, lib_objects in [
        ("modular", WORKLOADS[selection], modular_includes(manifest), libraries(build, manifest), objects),
        ("amalgamation", "main.c", [], ["pair.o"], [stage / "pair.o"]),
    ]:
        run([cc, "-std=c99", *flags, *client_seed, *defines(manifest), *headers,
             "-c", consumer, "-o", "client.o"], stage)
        run([cc, *flags, *link, "client.o", *implementation, "-o", "measured"], stage)
        run(["./measured"], stage)
        row = run(["size", "--format=berkeley", "measured"], stage).splitlines()[-1].split()
        text, data, bss = map(int, row[:3])
        records[name] = {"object_bytes": sum(p.stat().st_size for p in lib_objects),
                         "text": text, "data": data, "bss": bss,
                         "executable_bytes": (stage / "measured").stat().st_size}
    return records


def qualify(work, cc, cxx):
    tools = work / "toolchain"
    tools.mkdir()
    for name, command in [("cc", cc), ("c++", cxx), ("as", "as"), ("ld", "ld")]:
        (tools / name).symlink_to(shutil.which(command))
    base_build = work / "base-build"
    configure(base_build, cc, BASE)
    run(["cmake", "--build", base_build])
    report = {"compiler": run([cc, "--version"]).splitlines()[0],
              "cpp_compiler": run([cxx, "--version"]).splitlines()[0],
              "target": run([cc, "-dumpmachine"]).strip(),
              "linker": run(["ld", "--version"]).splitlines()[0],
              "qualification": {}, "source_bytes": {}, "profiles": {}}
    selections = {}
    for selection in WORKLOADS:
        stage, manifest = prepare(base_build, work, selection, cc)
        output = direct_consumers(stage, manifest, tools)
        report["qualification"][selection] = compare_behavior(
            selection, stage, manifest, base_build, cc, cxx, output)
        if selection in ("core", "ber", "full"):
            selections[selection] = stage, manifest
            report["revision"] = manifest["revision"]
            roots = {"source": ROOT, "build": base_build}
            inputs = [roots[i["origin"]] / i["path"] for i in manifest["inputs"]]
            modular = {ext: sum(len(p.read_bytes().replace(b"\r\n", b"\n")) for p in inputs if p.suffix == ext)
                       for ext in (".c", ".h", ".hpp")}
            report["source_bytes"][selection] = {
                "modular": modular, "amalgamation": {p: (stage / p).stat().st_size for p in OUTPUTS}}
    # GCC puts random identifiers in LTO objects. Give each modular source a
    # distinct stable seed, as for the pair and client in measure().
    seeds = work / "lto-seeds.cmake"
    full_manifest = selections["full"][1]
    seeds.write_text("".join(
        f'set_property(SOURCE "{i["path"]}" APPEND PROPERTY COMPILE_OPTIONS "-frandom-seed={i["path"]}")\n'
        for i in full_manifest["inputs"] if i["role"] == "source"), encoding="utf-8")
    for profile, (compile_flags, link_flags) in PROFILES.items():
        flags = BASE + compile_flags
        build = work / (profile + "-build")
        if profile != "base":
            extra = [f"-DCMAKE_PROJECT_INCLUDE={seeds}"] if "-flto" in flags else []
            configure(build, cc, flags, options=extra)
            run(["cmake", "--build", build])
        report["profiles"][profile] = {
            "compile_flags": flags, "link_flags": flags + link_flags,
            "selections": {name: measure(name, stage, manifest, build, cc, flags, link_flags)
                           for name, (stage, manifest) in selections.items()}}
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        result = qualify(Path(directory), shutil.which(os.environ.get("CC", "gcc")),
                         shutil.which(os.environ.get("CXX", "g++")))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
