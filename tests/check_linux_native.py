"""Check target ELF objects and loader metadata without executing target programs."""

import re

from check_symbols import expected_symbols, nm_symbols, tool_output

MACHINES = {"x64": "Advanced Micro Devices X86-64", "arm64": "AArch64"}
LOADERS = {"x64": "ld-linux-x86-64.so.2", "arm64": "ld-linux-aarch64.so.1"}


def check_headers(readelf, path, arch, types, count):
    headers = tool_output(readelf, "--file-header", "--wide", path)
    for field, expected in (("Class", {"ELF64"}), ("Data", {"2's complement, little endian"}),
                            ("Machine", {MACHINES[arch]}), ("Type", types)):
        values = re.findall(rf"^  {field}:\s*(.+)$", headers, re.MULTILINE)
        if field == "Type":
            values = [value.split()[0] for value in values]
        if len(values) != count or not values or set(values) - expected:
            raise ValueError(f"{path}: unexpected {field} for {count} ELF objects: {values}")


def required_glibc(output):
    versions = []
    in_needs = False
    for line in output.splitlines():
        if line.startswith("Version "):
            in_needs = line.startswith("Version needs section ")
        if in_needs:
            for name in re.findall(r"\bName: (GLIBC_\S+)", line):
                if not re.fullmatch(r"GLIBC_\d+(?:\.\d+)+", name):
                    raise ValueError(f"unsupported glibc requirement: {name}")
                version = tuple(map(int, name[6:].split(".")))
                if version > (2, 28):
                    raise ValueError(f"{name} exceeds glibc 2.28")
                versions.append(version)
    return versions


def dynamic_tags(readelf, path):
    output = tool_output(readelf, "--dynamic", "--wide", path)
    return re.findall(r"\((NEEDED|SONAME|RUNPATH|RPATH)\).*?\[(.*?)\]", output)


def inspect(prefix, probe, arch, linkage, tools, modules):
    shared = linkage == "shared"
    lib = prefix / "lib"
    readelf = tools["readelf"]
    versions = []
    sonames = set()
    dependencies = set()
    system = {"libc.so.6", LOADERS[arch]}
    for module in modules:
        path = lib / ("libopentlv_" + module + (".so" if shared else ".a"))
        count = 1 if shared else len(tool_output(tools["ar"], "t", path).splitlines())
        check_headers(readelf, path, arch, {"DYN"} if shared else {"REL"}, count)
        actual = nm_symbols(path, tools["nm"], shared, tools["objdump"])
        expected = expected_symbols(module)
        if actual != expected:
            raise ValueError(f"{path}: missing {sorted(expected - actual)}, extra {sorted(actual - expected)}")
        if shared:
            tags = dynamic_tags(readelf, path)
            names = [name for tag, name in tags if tag == "SONAME"]
            if len(names) != 1 or "/" in names[0] or (lib / names[0]).resolve(strict=True) != path.resolve():
                raise ValueError(f"{path}: unresolved SONAME {names}")
            sonames.update(names)
            needed = {name for tag, name in tags if tag == "NEEDED"}
            dependencies.update(needed)
            paths = [name for tag, name in tags if tag in ("RUNPATH", "RPATH")]
            if (needed - system or paths) and paths != ["$ORIGIN"]:
                raise ValueError(f"{path}: expected sibling lookup at $ORIGIN, found {paths}")
            versions.extend(required_glibc(tool_output(readelf, "--version-info", "--wide", path)))
            print(f"{path.name}: SONAME {names[0]}, NEEDED {sorted(needed)}, lookup {paths}")
    if dependencies - system - sonames:
        raise ValueError(f"unresolved shared dependencies: {dependencies - system - sonames}")

    check_headers(readelf, probe, arch, {"EXEC", "DYN"}, 1)
    needed = {name for tag, name in dynamic_tags(readelf, probe) if tag == "NEEDED"}
    if "libc.so.6" not in needed or needed - system != sonames:
        raise ValueError(f"{probe}: expected libc and {sorted(sonames)}, got {sorted(needed)}")
    probe_versions = required_glibc(tool_output(readelf, "--version-info", "--wide", probe))
    if not probe_versions:
        raise ValueError(f"{probe}: linked probe has no glibc version requirements")
    if not shared:
        versions.extend(probe_versions)
    highest = ".".join(map(str, max(versions))) if versions else None
    print(f"{arch} {linkage}: {len(modules)} modules verified, greatest required GLIBC version {highest}")
    return highest
