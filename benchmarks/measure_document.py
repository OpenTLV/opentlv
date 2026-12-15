# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Marek Cingel
"""Measure two clean library checkouts with one Document and structural IO harness on Linux."""

import argparse
import copy
import hashlib
import json
import math
import os
import shutil
import statistics
import subprocess
from collections import Counter, defaultdict
from pathlib import Path

from collect_performance import RELEASE_FLAGS, record_catalog
from performance_build import build_signature, request_codemodel
from run_callgrind import host_metadata

HERE = Path(__file__).resolve().parent
PROJECT = HERE / "document-comparison"
TIMING = ("--benchmark_min_time=8192x", "--benchmark_repetitions=3", "--benchmark_out_format=json")
PROFILES = {
    "document": ("parse/flat0", "parse/flat64", "parse-located/chain4", "find/flat64",
                 "replace/flat64", "erase/chain4", "subtree/chain4", "measure/chain4",
                 "encode-selected/chain4", "encode/chain4"),
    "structure": ("flat-read/flat64", "tree-read/flat64", "tree-write/chain4"),
}
MEMORY = ("allocation_requests", "start_bytes", "peak_bytes", "live_bytes", "failure_live_bytes")


def save(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True, allow_nan=False) + "\n", encoding="utf-8")


def configure(source, build, shared):
    request_codemodel(build)
    args = ["cmake", "-G", "Ninja", "-S", source if shared else PROJECT, "-B", build,
            "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_C_FLAGS_RELEASE={RELEASE_FLAGS}",
            f"-DCMAKE_CXX_FLAGS_RELEASE={RELEASE_FLAGS}", "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF",
            "-DCMAKE_BUILD_RPATH_USE_ORIGIN=ON"]
    if shared:
        args += ["-DBUILD_SHARED_LIBS=ON", "-DOPENTLV_BUILD_FOOTPRINT=ON"]
        targets = ["opentlv_document", "opentlv_benchmark_metadata"]
    else:
        args += ["-DBUILD_SHARED_LIBS=OFF", f"-DOPENTLV_SOURCE={source}"]
        if os.environ.get("OPENTLV_GOOGLE_BENCHMARK_URL"):
            args.append("-DOPENTLV_GOOGLE_BENCHMARK_URL=" + os.environ["OPENTLV_GOOGLE_BENCHMARK_URL"])
        targets = ["opentlv_document_benchmark", "opentlv_structure_benchmark", "opentlv_document_callgrind"]
    subprocess.run(args, check=True)
    subprocess.run(["cmake", "--build", build, "--target", *targets], check=True)
    measured = ["opentlv_core", "opentlv_io", "opentlv_document"]
    binaries = build if shared else build / "library"
    if (binaries / ("libopentlv_format_io.so" if shared else "libopentlv_format_io.a")).is_file():
        measured.append("opentlv_format_io")
    if not shared:
        measured += targets + ["opentlv_structure_workloads", "opentlv_document_workloads", "benchmark"]
    return build_signature(build, source, measured)


def timing(probe, directory, document, cpu):
    directory.mkdir()
    record_catalog(probe, directory)
    ids = (directory / "workloads.txt").read_text().splitlines()
    path = directory / "timing.json"
    with (directory / "timing.log").open("w") as log:
        subprocess.run(["taskset", "-c", str(cpu), probe, *TIMING, f"--benchmark_out={path}"], stdout=log, check=True)
    samples = defaultdict(list)
    memory = {}
    for row in json.loads(path.read_text())["benchmarks"]:
        if row["run_type"] != "iteration":
            continue
        name = row["run_name"].removesuffix("/real_time")
        ns = row["real_time"]
        if (row.get("error_occurred") or row["time_unit"] != "ns" or row["iterations"] != 8192
                or not math.isfinite(ns) or ns <= 0):
            raise ValueError(f"{name}: invalid timing sample")
        samples[name].append(ns)
        if document:
            fields = MEMORY if row["allocation_requests"] else MEMORY[:-1]
            values = {key: row[key] for key in fields}
            if values != memory.setdefault(name, values):
                raise ValueError(f"{name}: allocation counts changed between repetitions")
    if set(samples) != set(ids) or any(len(times) != 3 for times in samples.values()):
        raise ValueError(f"{path}: incomplete timing repetitions")
    return {name: statistics.median(times) for name, times in samples.items()}, memory


def instructions(probe, directory, name):
    counts = []
    for repeat in (1, 2):
        profile = directory / (name.replace("/", "-") + f".{repeat}.out")
        subprocess.run(["valgrind", "--command-line-only=yes", "--tool=callgrind", "--collect-atstart=no",
                        "--cache-sim=no", "--branch-sim=no", f"--callgrind-out-file={profile}",
                        f"--log-file={profile}.log", probe, name], check=True)
        lines = profile.read_text().splitlines()
        total, = (line.split()[1] for line in lines if line.startswith("totals:"))
        if "events: Ir" not in lines or not total.isdecimal() or int(total) == 0:
            raise ValueError(f"{profile}: expected a positive Ir count")
        counts.append(int(total))
    if counts[0] != counts[1]:
        raise ValueError(f"{name}: instruction counts differ between repeats: {counts}")
    return counts[0]


def collect(source, directory, cpu):
    changes = subprocess.check_output(["git", "-C", source, "status", "--porcelain"])
    if changes:
        raise ValueError(f"{source}: use a clean library checkout")
    revision = subprocess.check_output(["git", "-C", source, "rev-parse", "HEAD"], text=True).strip()
    directory.mkdir()
    results = {}
    settings = {}
    for linkage in ("static", "shared"):
        build = directory / linkage
        shared = linkage == "shared"
        settings[linkage] = configure(source, build, shared)
        binaries = build if shared else build / "library"
        metadata = build / "benchmarks/Release/metadata.json"
        if not shared:
            for family, cases in PROFILES.items():
                target = binaries / f"opentlv_{family}_benchmark"
                times, memory = timing(target, directory / family, family == "document", cpu)
                for name, ns in times.items():
                    results[f"ns/{family}/{name}"] = ns
                for name, counters in memory.items():
                    for key, value in counters.items():
                        results[f"{key}/{family}/{name}"] = int(value)
                for case in cases:
                    name = f"{family}/c99/v1/{case}"
                    results["Ir/" + name] = instructions(binaries / "opentlv_document_callgrind",
                                                          directory / family, name)
        artifact = binaries / ("libopentlv_document.so" if shared else "libopentlv_document.a")
        output = directory / f"{linkage}-footprint.json"
        artifacts = ["--artifact", "document", artifact]
        if "opentlv_format_io" in settings[linkage]:
            artifacts += ["--artifact", "format_io", artifact.with_name(
                artifact.name.replace("_document", "_format_io"))]
        subprocess.run(["python3", "-B", HERE / "footprint/report.py", "--metadata", metadata,
                        "--size-tool", shutil.which("size"), *artifacts, "--output", output], check=True)
        sections = Counter()
        files = 0
        for library in json.loads(output.read_text())["artifacts"].values():
            files += library["file_bytes"]
            sections.update(library["section_bytes"])
        results[f"bytes/{linkage}/file"] = files
        for section, size in sections.items():
            results[f"bytes/{linkage}/{section}"] = size
    save(directory / "settings.json", settings)
    return revision, settings, results


def settings_with_format_io(settings):
    """Project the documented extra dependency onto an older build for an exact comparison."""
    if "opentlv_format_io" in settings["static"]:
        return settings
    expected = copy.deepcopy(settings)
    for linkage, targets in expected.items():
        fmt = targets["opentlv_format_io"] = copy.deepcopy(targets["opentlv_io"])
        for group in fmt["compile"]:
            group["defines"] = sorted([
                define.replace("OPENTLV_IO_API=", "OPENTLV_FORMAT_IO_API=")
                .replace("opentlv_io_EXPORTS", "opentlv_format_io_EXPORTS")
                for define in group["defines"]] + ["OPENTLV_LINKED_FORMAT_IO"])
        for group in targets["opentlv_document"]["compile"]:
            imported = [define.replace("OPENTLV_IO_API=", "OPENTLV_FORMAT_IO_API=")
                        for define in group["defines"] if define.startswith("OPENTLV_IO_API=")]
            group["defines"] = sorted(group["defines"] + imported + ["OPENTLV_LINKED_FORMAT_IO"])
        consumers = (["opentlv_document"] if linkage == "shared"
                     else ["opentlv_document_benchmark", "opentlv_document_callgrind"])
        library = "libopentlv_io.so" if linkage == "shared" else "library/libopentlv_io.a"
        for name in consumers:
            links = targets[name]["link"]
            links.insert(links.index(library) + 1, library.replace("_io.", "_format_io."))
    return expected


def compare(baseline, candidate, output):
    output.mkdir(parents=True)
    os.environ.update(LC_ALL="C", LD_BIND_NOW="1")
    cpu = min(os.sched_getaffinity(0))
    reference, reference_settings, before = collect(baseline, output / "baseline", cpu)
    revision, settings, after = collect(candidate, output / "candidate", cpu)
    if ("opentlv_format_io" in settings["static"]) != ("opentlv_format_io" in reference_settings["static"]):
        comparable = settings_with_format_io(settings) == settings_with_format_io(reference_settings)
    else:
        comparable = settings == reference_settings
    # Linkers can introduce or eliminate an individual ELF section.
    for key in before.keys() ^ after.keys():
        if key.startswith("bytes/") and not key.endswith("/file"):
            before.setdefault(key, 0)
            after.setdefault(key, 0)
    if not comparable or before.keys() != after.keys():
        raise ValueError("Build settings or measured metric sets differ")
    protocol = [*HERE.glob("document*.cpp"), HERE / "document.hpp", HERE / "structure.cpp",
                HERE / "structure.hpp", HERE / "structure_benchmark.cpp", PROJECT / "CMakeLists.txt",
                HERE / "CMakeLists.txt", HERE / "metadata.cmake", HERE / "write_metadata.cmake",
                HERE / "run_callgrind.py", HERE / "performance_build.py", HERE / "collect_performance.py",
                HERE / "footprint/report.py", Path(__file__)]
    # All protocol inputs are text. Match Git's LF representation on either checkout style.
    digests = {str(p.relative_to(HERE)): hashlib.sha256(p.read_bytes().replace(b"\r\n", b"\n")).hexdigest()
               for p in protocol}
    footprint = json.loads((output / "candidate/static-footprint.json").read_text())
    save(output / "comparison.json", {
        "baseline": reference, "candidate": revision, "host": host_metadata(),
        "valgrind": subprocess.check_output(["valgrind", "--version"], text=True).strip(),
        "timing_options": TIMING, "timing_cpu": cpu, "flags": RELEASE_FLAGS,
        "compilers": footprint["build"]["compilers"], "tools": footprint["build"]["tools"],
        "section_tool": footprint["section_tool"],
        "harness_sha256": digests,
        "metrics": {k: {"baseline": before[k], "candidate": after[k], "delta": after[k] - before[k]}
                    for k in before},
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("baseline", "candidate", "output"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    compare(args.baseline.resolve(), args.candidate.resolve(), args.output.resolve())
