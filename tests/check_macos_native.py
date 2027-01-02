"""Inspect Apple Silicon package binaries and the relocated examples' dyld traces."""

from pathlib import Path
import re
import subprocess
import tempfile

from check_symbols import expected_symbols, tool_output


def apple(tool, *args):
    return tool_output("xcrun", "--sdk", "macosx", tool, *args)


def check_macho(path, kind, sdk):
    if apple("lipo", "-archs", path).split() != ["arm64"]:
        raise ValueError(f"{path}: expected a thin arm64 binary")
    header = apple("otool", "-hv", path)
    if not re.search(rf"^\s*MH_MAGIC_64\s+ARM64\s+ALL\s+\S+\s+{kind}\s", header, re.MULTILINE):
        raise ValueError(f"{path}: unexpected Mach-O header\n{header}")
    commands = apple("otool", "-l", path)
    versions = [block for block in re.split(r"^Load command \d+\s*$", commands, flags=re.MULTILINE)
                if re.search(r"^\s*cmd LC_BUILD_VERSION$", block, re.MULTILINE)]
    if len(versions) != 1:
        raise ValueError(f"{path}: expected one LC_BUILD_VERSION, found {len(versions)}")
    fields = dict(re.findall(r"^\s*(platform|sdk|minos)\s+(\S+)$", versions[0], re.MULTILINE))
    if (fields.get("platform", "").lower() not in ("1", "macos") or fields.get("minos") != "11.0"
            or (kind != "OBJECT" and fields.get("sdk") != sdk)):
        raise ValueError(f"{path}: unexpected platform, deployment target or SDK {fields}")
    return commands


def check_archive(path, sdk):
    # BSD ar can list its ranlib symbol index alongside the object members.
    indexes = {"__.SYMDEF", "__.SYMDEF SORTED", "__.SYMDEF_64", "__.SYMDEF_64 SORTED"}
    members = [name for name in apple("ar", "-t", path).splitlines() if name not in indexes]
    if not members or len(members) != len(set(members)) or any(
            Path(name).name != name or not name.endswith(".o") for name in members):
        raise ValueError(f"{path}: invalid object member list {members}")
    with tempfile.TemporaryDirectory() as objects:
        subprocess.run(["xcrun", "--sdk", "macosx", "ar", "-x", path], cwd=objects, check=True)
        for name in members:
            check_macho(Path(objects) / name, "OBJECT", sdk)


def check_dylib(path, names, sdk):
    commands = check_macho(path, "DYLIB", sdk)
    install_id = "@rpath/" + path.name
    ids = apple("otool", "-D", path).splitlines()[1:]
    if ids != [install_id]:
        raise ValueError(f"{path}: expected {install_id}, found {ids}")
    rpaths = re.findall(r"^\s*cmd LC_RPATH\s+cmdsize \d+\s+path (.+?) \(offset \d+\)", commands, re.MULTILINE)
    if rpaths != ["@loader_path"]:
        raise ValueError(f"{path}: unexpected runtime search paths {rpaths}")
    deps = [line.strip().split(" (", 1)[0] for line in apple("otool", "-L", path).splitlines()[1:]]
    if install_id not in deps or set(deps) - names - {"/usr/lib/libSystem.B.dylib"}:
        raise ValueError(f"{path}: unexpected install names {deps}")
    print(f"{path.name}: {', '.join(deps)}, rpath {rpaths[0]}", flush=True)


def inspect(prefix, linkage, modules, sdk):
    names = {f"@rpath/libopentlv_{module}.dylib" for module in modules}
    for module in modules:
        shared = linkage == "shared"
        path = prefix / "lib" / ("libopentlv_" + module + (".dylib" if shared else ".a"))
        if shared:
            check_dylib(path, names, sdk)
        else:
            check_archive(path, sdk)
        symbols = set()
        for row in apple("nm", "-gU", path).splitlines():
            if not row.strip() or row.endswith(":"):
                continue
            match = re.fullmatch(r"\s*[0-9a-fA-F]+\s+T\s+_(\S+)", row)
            if not match:
                raise ValueError(f"{path}: unexpected external definition {row}")
            symbols.add(match[1])
        expected = expected_symbols(module)
        if symbols != expected:
            raise ValueError(f"{path}: missing {sorted(expected - symbols)}, extra {sorted(symbols - expected)}")
        print(f"PASS {path.name}: arm64, macOS 11.0, {len(symbols)} public functions", flush=True)


def loaded_modules(trace):
    # dyld prints one absolute image path per line, optionally preceded by its UUID.
    images = [Path(match[1]) for line in trace.splitlines()
              if (match := re.match(r"^dyld(?:\[\d+\])?:\s+(?:<[^>]+>\s+|loaded:\s+)?(/.+)$", line))]
    if not images:
        raise ValueError(f"missing dyld image trace:\n{trace}")
    return {image.resolve() for image in images if image.name.startswith("libopentlv_")}
