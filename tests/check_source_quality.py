"""Check formatting and static analysis of first-party C99 and C++17 files."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from time import monotonic


ROOT = Path(__file__).resolve().parents[1]
SOURCE_DIRS = ("include", "src", "examples", "tests", "benchmarks")
EXCLUDED_DIRS = {"CMakeFiles", "_deps", "build", "generated", "third_party", "vendor"}
SUFFIXES = {".c", ".h", ".cc", ".cpp", ".cxx", ".hh", ".hpp", ".hxx"}
TOOLS = {
    # Queue the short tools before the clang-tidy groups.
    "format": ("clang-format", "CLANG_FORMAT", "18.1.8"),
    "cppcheck": ("cppcheck", "CPPCHECK", "2.13.0"),
    "tidy": ("clang-tidy", "CLANG_TIDY", "18.1.8"),
}


def source_files():
    files = set()
    for source_dir in SOURCE_DIRS:
        for directory, children, names in os.walk(ROOT / source_dir):
            if "CMakeCache.txt" in names:
                children.clear()
                continue
            children[:] = [name for name in children if name not in EXCLUDED_DIRS]
            for name in names:
                path = Path(directory, name)
                if path.suffix in SUFFIXES and not path.is_symlink():
                    files.add(path.relative_to(ROOT))
    return files


def tool_path(check):
    name, variable, version = TOOLS[check]
    program = os.environ.get(variable, name)
    executable = shutil.which(program)
    if not executable:
        raise ValueError(f"Cannot find {program}. Install {name} {version} or set {variable}.")
    output = subprocess.check_output([executable, "--version"], text=True).strip()
    if not re.search(rf"\b{re.escape(version)}(?![\d.])", output):
        raise ValueError(f"Expected {name} {version}, found {output}")
    print(f"Checking with {name} {version}", flush=True)
    return executable


# The released v0.1.0 probes keep their original names. Analyze each one
# through the source that includes it after the reviewed rename map.
RELEASED_PROBES = {
    "abi_layout.cpp": Path("tests/abi/v0_1_0_abi_layout.cpp"),
    "core.h": Path("tests/abi/v0_1_0_abi_layout.cpp"),
    "io.h": Path("tests/abi/v0_1_0_abi_layout.cpp"),
    "cpp_api.cpp": Path("tests/abi/v0_1_0_cpp_api.cpp"),
    "fixed-behavior.hpp": Path("tests/io/diagnostic_test.cpp"),
}


def analysis_inputs(files):
    groups = {"c": set(), "c++": set()}
    for path in files:
        if path.parent == Path("tests/baselines/v0.1.0") and path.name in RELEASED_PROBES:
            groups["c++"].add(RELEASED_PROBES[path.name])
        elif path.parent.parent == Path("tests/baselines") and path.name in ("core.h", "io.h", "document.h"):
            # These X-macro lists require the consumer's types and macro definition.
            groups["c++"].add(path.with_name("abi_layout.cpp"))
        elif path.suffix == ".c":
            groups["c"].add(path)
        elif path.suffix == ".h" and path != Path("tests/io/expect_view.h"):
            groups["c"].add(path)
            if path.parts[0] == "include" or path == Path("benchmarks/adapter.h"):
                groups["c++"].add(path)
        else:
            groups["c++"].add(path)
    return groups


def run_group(check, executable, language, paths, clang_args):
    if check == "format":
        command = [executable, "--dry-run", "--Werror", *paths]
    else:
        standard = "c99" if language == "c" else "c++17"
        if check == "tidy":
            flags = ["-x", language, f"-std={standard}", "-Iinclude", *clang_args]
            command = [executable, "--quiet", f"--config-file={ROOT / '.clang-tidy'}",
                       *paths, "--", *flags]
        else:
            # Cppcheck normally infers __cplusplus from the file extension. Select the
            # same C++17 branches when a dual-language .h file is the primary input.
            model = ["-D__cplusplus=201703L", "--library=googletest"] if language == "c++" else []
            # The fixture takes an owned snapshot outside the measured benchmark interval.
            suppression = "--suppress=passedByValue:benchmarks/fixtures.cpp:129"
            command = [executable, "--quiet", "--error-exitcode=1", "--enable=warning,performance,portability",
                       "--platform=unix64", f"--language={language}", f"--std={standard}", "-Iinclude",
                       *model, suppression, *paths]
    started = monotonic()
    result = subprocess.run(command, cwd=ROOT, check=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace")
    return started, monotonic(), result.stdout


def partition(paths, count):
    ordered = sorted(paths)
    # Interleave directories so the costly C++ test sources run across groups.
    return [ordered[index::count] for index in range(count)]


def check_groups(check, inputs):
    for language, paths in inputs.items():
        if not paths:
            continue
        # Several small C++ groups per worker absorb uneven translation-unit costs.
        count = min(12, len(paths)) if (check, language) == ("tidy", "c++") else 1
        groups = partition(paths, count)
        assigned = Counter(path for group in groups for path in group)
        if len(groups) != count or not all(groups) or assigned != Counter(paths):
            raise ValueError(f"Incomplete or duplicated input in {check} {language} groups")
        for index, group in enumerate(groups, 1):
            label = f"{check} {language} {index}/{count}" if language else check
            yield label, language, group


def run_checks(checks, files, clang_args):
    inputs = analysis_inputs(files)
    spans = {check: [] for check in checks}
    pending = {}
    with ThreadPoolExecutor(max_workers=4) as pool:
        for check in checks:
            executable = tool_path(check)
            for label, language, group in check_groups(check, {"": files} if check == "format" else inputs):
                future = pool.submit(run_group, check, executable, language, group, clang_args)
                pending[future] = check, label
        failure = None
        longest = (0, "")
        for future in as_completed(pending):
            check, label = pending[future]
            try:
                start, end, output = future.result()
            except (OSError, subprocess.CalledProcessError) as error:
                print(f"FAILED {label}: {error}", file=sys.stderr, flush=True)
                if isinstance(error, subprocess.CalledProcessError) and error.stdout:
                    print(error.stdout.rstrip("\n"), file=sys.stderr, flush=True)
                failure = error
                continue
            print(f"{label} finished in {end - start:.2f}s", flush=True)
            if output:
                print(output.rstrip("\n"), flush=True)
            spans[check].append((start, end))
            longest = max(longest, (end - start, label))
        if failure is not None:
            raise failure
    for check, times in spans.items():
        elapsed = max(end for _, end in times) - min(start for start, _ in times)
        print(f"{check} elapsed: {elapsed:.2f}s")
    print(f"Longest group: {longest[1]} ({longest[0]:.2f}s)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", choices=TOOLS, help="run just this check (default: all)")
    parser.add_argument("--system-include", action="append", type=Path, default=[], metavar="DIR",
                        help="additional system header directory for clang-tidy (repeatable)")
    parser.add_argument("--clang-arg", action="append", default=[], metavar="ARG",
                        help="additional compiler flag for clang-tidy, e.g. --clang-arg=--target=...")
    parser.add_argument("files", type=Path, nargs="*", help="restrict checks to these first-party files")
    args = parser.parse_args()
    files = source_files()
    if args.files:
        requested = {path.resolve().relative_to(ROOT) for path in args.files}
        unknown = requested - files
        if unknown:
            parser.error(f"file outside first-party scope: {min(unknown)}")
        files = requested
    if not files:
        parser.error("no first-party C or C++ files found")
    clang_args = [f"-isystem{path.resolve()}" for path in args.system_include] + args.clang_arg
    run_checks([args.check] if args.check else TOOLS, files, clang_args)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as error:
        sys.exit(str(error))
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
