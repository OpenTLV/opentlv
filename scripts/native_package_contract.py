"""List v0.4.0 native package names or verify an archive before extraction."""

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import stat
import tarfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
SCHEMA = json.loads((ROOT / "docs/native-package-v1.schema.json").read_text(encoding="utf-8"))
MANIFEST = "opentlv-native.json"
MODULES = ("core", "io", "format_io", "ber", "document")


def packages():
    """Derive archive and install-prefix names from the manifest's release matrix."""
    version = SCHEMA["properties"]["version"]["const"]
    for ref in SCHEMA["properties"]["target"]["oneOf"]:
        platform = SCHEMA["$defs"][ref["$ref"].split("/")[-1]]["properties"]
        os_name = platform["os"]["const"]
        extension = ".zip" if os_name == "windows" else ".tar.gz"
        for arch in platform["arch"]["enum"]:
            for linkage in SCHEMA["properties"]["linkage"]["enum"]:
                root = f"opentlv-{version}-{os_name}-{arch}-{linkage}"
                yield root + extension, root, (os_name, arch, linkage)


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def archive_members(path):
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as archive:
            for entry in archive.infolist():
                mode = stat.S_IFMT(entry.external_attr >> 16)
                if mode not in (0, stat.S_IFDIR if entry.is_dir() else stat.S_IFREG):
                    raise ValueError(f"unsupported ZIP member: {entry.filename}")
                with archive.open(entry) as stream:
                    if entry.is_dir():
                        yield entry.filename[:-1], "directory", None
                    else:
                        yield entry.filename, "file", stream
    else:
        with tarfile.open(path, "r:gz") as archive:
            for entry in archive:
                if entry.isdir():
                    yield entry.name, "directory", None
                elif entry.issym():
                    yield entry.name, "symlink", entry.linkname
                elif entry.isfile():
                    with archive.extractfile(entry) as stream:
                        yield entry.name, "file", stream
                else:
                    raise ValueError(f"unsupported tar member: {entry.name}")


def inventory(path, root):
    files = {}
    seen = set()
    directories = set()
    manifest = None
    prefix = root + "/"
    for name, kind, data in archive_members(path):
        if name in seen:
            raise ValueError(f"duplicate archive member: {name}")
        seen.add(name)
        if kind == "directory":
            directories.add(name)
        if name == root and kind == "directory":
            continue
        if not name.startswith(prefix):
            raise ValueError(f"outside expected root {root}: {name}")
        relative = name[len(prefix):]
        if not re.fullmatch(SCHEMA["properties"]["files"]["propertyNames"]["pattern"], relative):
            raise ValueError(f"invalid member path: {name}")
        if kind == "directory":
            continue
        if relative == MANIFEST:
            if kind != "file":
                raise ValueError("manifest must be a regular file")
            manifest = json.loads(data.read().decode("utf-8"), object_pairs_hook=unique_keys)
            continue
        digest = hashlib.sha256()
        record = {"type": kind}
        if kind == "symlink":
            record["target"] = data
            digest.update(data.encode("utf-8"))
        else:
            for block in iter(lambda: data.read(65536), b""):
                digest.update(block)
        record["sha256"] = digest.hexdigest()
        files[relative] = record
    # Files and links cannot double as implicit parent directories.
    parents = {str(parent) for name in seen for parent in PurePosixPath(name).parents}
    if parents & (seen - directories):
        raise ValueError("archive contains a non-directory ancestor")
    return manifest, files


def shared_library_paths(files, module, os_name):
    stem = f"lib/libopentlv_{module}"
    suffix = r"\.so(?:\.\d+)*" if os_name == "linux" else r"(?:\.\d+)*\.dylib"
    paths = {name for name in files if re.fullmatch(re.escape(stem) + suffix, name)}
    linker_name = stem + (".so" if os_name == "linux" else ".dylib")
    if linker_name not in paths or sum(files[name]["type"] == "file" for name in paths) != 1:
        raise ValueError(f"expected a linker name and one shared binary for {module}")
    for name in paths:
        visited = set()
        while files[name]["type"] == "symlink":
            visited.add(name)
            name = "lib/" + files[name]["target"]
            if name in visited or name not in paths:
                raise ValueError(f"broken or cyclic library link: {name}")
    return paths


def check_layout(files, os_name, linkage):
    required = {p.relative_to(ROOT).as_posix() for p in (ROOT / "include/opentlv").rglob("*")
                if p.suffix in (".h", ".hpp")}
    required.update("lib/cmake/OpenTLV/" + name for name in (
        "OpenTLVConfig.cmake", "OpenTLVConfig-release.cmake", "OpenTLVConfigVersion.cmake"))
    required.add("share/licenses/OpenTLV/LICENSE")
    for example in ("c99/ber.c", "c99/CMakeLists.txt", "cpp17/document.cpp", "cpp17/CMakeLists.txt"):
        required.add("share/OpenTLV/examples/" + example)
    shared = set()
    for module in MODULES:
        if os_name == "windows":
            required.add(f"lib/opentlv_{module}.lib")
            if linkage == "shared":
                required.add(f"bin/opentlv_{module}.dll")
        elif linkage == "static":
            required.add(f"lib/libopentlv_{module}.a")
        else:
            shared.update(shared_library_paths(files, module, os_name))
    expected = required | shared
    if expected != files.keys():
        raise ValueError(f"missing {sorted(expected - files.keys())}, extra {sorted(files.keys() - expected)}")
    if any(files[name]["type"] != "file" for name in required):
        raise ValueError("only Unix shared library aliases may be symlinks")


def verify(path, source_sha):
    from jsonschema import Draft202012Validator
    candidates = {name: (root, variant) for name, root, variant in packages()}
    if path.name not in candidates:
        raise ValueError(f"unrecognized native archive name: {path.name}")
    root, variant = candidates[path.name]
    manifest, files = inventory(path, root)
    Draft202012Validator(SCHEMA).validate(manifest)
    target = manifest["target"]
    if (target["os"], target["arch"], manifest["linkage"]) != variant:
        raise ValueError("manifest target or linkage disagrees with archive name")
    if source_sha != manifest["source_sha"]:
        raise ValueError("manifest does not match expected source revision")
    if manifest["files"] != files:
        raise ValueError("manifest inventory differs from archived paths, types, targets or digests")
    if target["os"] == "linux" and target["glibc_required"] is not None:
        observed = [int(n) for n in target["glibc_required"].split(".")]
        floor = [int(n) for n in target["glibc_min"].split(".")]
        if observed > floor + [0] * max(0, len(observed) - len(floor)):
            raise ValueError("required glibc exceeds the release baseline")
    check_layout(files, target["os"], manifest["linkage"])
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("list")
    check = commands.add_parser("verify")
    check.add_argument("archive", type=Path)
    check.add_argument("--source-sha", required=True)
    args = parser.parse_args()
    if args.command == "list":
        for name, root, _ in packages():
            print(name, root)
        return
    try:
        from jsonschema.exceptions import ValidationError
    except ImportError:
        parser.exit(1, "archive verification requires jsonschema 4.x with Draft 2020-12 support\n")
    try:
        verify(args.archive, args.source_sha)
    except (ValueError, OSError, tarfile.TarError, zipfile.BadZipFile, ValidationError) as error:
        parser.exit(1, f"{args.archive}: {error}\n")
    print(f"Verified package inventory and manifest: {args.archive.name}")


if __name__ == "__main__":
    main()
