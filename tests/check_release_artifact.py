"""Reproduce the release archives and exercise their modular and standalone consumers."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests/composition"))
from check_manifest import MODULES, verify as verify_manifest
from package_amalgamation import MANIFEST, distribution_files, write_archive
from package_source import GIT, release_version
from release_assets import amalgamation_name, write_checksums


def package_checkout(directory, commit, version, autocrlf):
    checkout = directory / "checkout"
    archive_dir = directory / "archive"
    subprocess.run(["git", "init", "--quiet", checkout], check=True)
    subprocess.run(["git", "config", "core.autocrlf", autocrlf], cwd=checkout, check=True)
    subprocess.run(["git", "fetch", "--quiet", "--depth=1", "--no-tags", ROOT, commit],
                   cwd=checkout, check=True)
    subprocess.run(["git", "checkout", "--quiet", "--detach", commit], cwd=checkout, check=True)
    subprocess.run([sys.executable, "-B", "scripts/package_source.py", "--output-dir", archive_dir,
                    "--version", version], cwd=checkout, check=True)
    files = distribution_files(checkout, directory, commit)
    archive = archive_dir / amalgamation_name(version)
    write_archive(archive, files, commit)
    return archive_dir


def unpack_and_check(archive, work, commit, prefix):
    # Include trees as well as blobs so extra directories and duplicate names
    # fail the same inventory check as unexpected files.
    entries = subprocess.check_output([*GIT, "ls-tree", "-r", "-t", "-z", commit])
    expected = {prefix: ("040000", None)}
    for entry in entries.rstrip(b"\0").split(b"\0"):
        metadata, path = entry.split(b"\t", 1)
        mode, _, oid = metadata.decode("ascii").split()
        expected[f"{prefix}/{path.decode('utf-8')}"] = (mode, oid)
    if f"{prefix}/LICENSE" not in expected:
        raise SystemExit("Release candidate is missing LICENSE")
    timestamp = int(subprocess.check_output([*GIT, "show", "-s", "--format=%ct", commit]))

    with tarfile.open(archive, "r:gz") as package:
        if package.pax_headers.get("comment") != commit:
            raise SystemExit("Archive commit metadata differs from the candidate")
        for member in package:
            if member.name not in expected:
                raise SystemExit(f"Unexpected or duplicate archive member: {member.name}")
            mode, oid = expected.pop(member.name)
            permissions = 0o755 if mode == "040000" else int(mode, 8) & 0o777
            if member.mode != permissions or member.mtime != timestamp:
                raise SystemExit(f"Archive permissions or timestamp differ for {member.name}")
            if mode == "040000" and member.isdir():
                continue
            if mode not in ("100644", "100755") or not member.isfile():
                raise SystemExit(f"Unexpected member type: {member.name}")
            data = package.extractfile(member).read()
            digest = hashlib.new("sha1" if len(oid) == 40 else "sha256")
            digest.update(f"blob {len(data)}\0".encode("ascii"))
            digest.update(data)
            if digest.hexdigest() != oid:
                raise SystemExit(f"Archive contents differ from Git: {member.name}")
            path = work / member.name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            path.chmod(permissions)
    if expected:
        raise SystemExit(f"Missing archive members: {sorted(expected)}")
    return work / prefix


def check_consumers(archive, work, commit, prefix, package_presets):
    source = unpack_and_check(archive, work, commit, prefix)
    env = dict(os.environ, TMPDIR=str(work), TEMP=str(work), TMP=str(work))
    if package_presets:
        for preset in package_presets:
            subprocess.run(["cmake", "--preset", preset], cwd=source, env=env, check=True)
            subprocess.run(["ctest", "--preset", preset, "--verbose"], cwd=source, env=env, check=True)
    else:
        for linkage in ([], ["--shared"]):
            subprocess.run([sys.executable, "-B", "tests/check_cmake_package.py", "--check-symbols",
                            *linkage], cwd=source, env=env, check=True)
    return source


def check_standalone(archive, work, source, commit, version):
    # Regenerate from the Git-verified source, including for downloaded draft assets.
    expected = distribution_files(source, work, commit)
    root = archive.name[:-len(".tar.gz")]
    stage = work / root
    with tarfile.open(archive, "r:gz") as package:
        for member in package:
            parts = member.name.split("/", 1)
            if len(parts) != 2 or parts[0] != root or parts[1] not in expected or not member.isfile():
                raise ValueError(f"{archive.name}: unexpected or duplicate member {member.name}")
            name = parts[1]
            data = package.extractfile(member).read()
            if data != expected.pop(name):
                raise ValueError(f"{member.name} differs from the candidate")
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    if expected:
        raise ValueError(f"{archive.name}: missing {sorted(expected)}")
    manifest = json.loads(verify_manifest(stage / MANIFEST, source, work / "build",
                                          MODULES, list(MODULES), revision=commit))
    if manifest["options"]["build_shared_libs"] is not False or manifest["library_version"] != version:
        raise ValueError("Expected the full static composition for the candidate version")

    if os.name == "nt":
        commands = [["cl", "/nologo", "/std:c11", "/TC", "/c", "opentlv.c"],
                    ["cl", "/nologo", "/std:c11", "/I.", "examples/write.c",
                     "opentlv.obj", "/Fewrite-c.exe"],
                    ["cl", "/nologo", "/std:c++17", "/EHsc", "/I.", "examples/write.cpp",
                     "opentlv.obj", "/Fewrite-cpp.exe"]]
        run_examples(stage, commands)
    else:
        compilers = [(os.environ.get("CC", "cc"), os.environ.get("CXX", "c++"))]
        if shutil.which("clang") and shutil.which("clang++"):
            compilers.append(("clang", "clang++"))
        for cc, cxx in compilers:
            run_examples(stage, [[cc, "-std=c99", "-c", "opentlv.c", "-o", "opentlv.o"],
                                 [cc, "-std=c99", "-I.", "examples/write.c", "opentlv.o", "-o", "write-c"],
                                 [cxx, "-std=c++17", "-I.", "examples/write.cpp", "opentlv.o", "-o", "write-cpp"]])


def run_examples(stage, commands):
    for command in commands:
        subprocess.run(command, cwd=stage, check=True)
    for name in ("write-c", "write-cpp"):
        binary = stage / (name + ".exe" if os.name == "nt" else name)
        if subprocess.check_output([binary], cwd=stage, text=True) != "12 34 00 03 AA BB CC\n":
            raise ValueError(f"Unexpected output from {binary}")


def verify(output_dir, ref, version, package_presets=None, staged_archive=None):
    commit = subprocess.check_output([*GIT, "rev-parse", "--verify", "--end-of-options",
                                      ref + "^{commit}"], text=True).strip()
    version = release_version(commit, version)
    prefix = f"opentlv-{version}"
    source_name = f"{prefix}-source.tar.gz"
    standalone_name = amalgamation_name(version)
    output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output_dir) as directory:
        work = Path(directory)
        if staged_archive is not None:
            if staged_archive.name != source_name:
                raise SystemExit(f"Unexpected staged archive name: {staged_archive.name}")
            source = check_consumers(staged_archive, work, commit, prefix, package_presets)
            check_standalone(staged_archive.with_name(standalone_name), work, source, commit,
                             release_version(commit, None))
            return
        first = package_checkout(work / "first", commit, version, "false")
        second = package_checkout(work / "second", commit, version, "true")
        for name in (source_name, standalone_name):
            if (first / name).read_bytes() != (second / name).read_bytes():
                raise SystemExit(f"The two builds produced different bytes for {name}")
        source = check_consumers(first / source_name, work, commit, prefix, package_presets)
        check_standalone(first / standalone_name, work, source, commit, release_version(commit, None))
        archives = [(first / name).replace(output_dir / name) for name in (source_name, standalone_name)]
        print(write_checksums(*archives).read_text(encoding="ascii"), end="")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_dir", type=Path, help="destination for the verified archive")
    parser.add_argument("--ref", default="HEAD", help="candidate Git ref (default: HEAD)")
    parser.add_argument("--version", help="release version passed to the packager")
    parser.add_argument("--staged-archive", type=Path, help="exercise these downloaded bytes directly")
    parser.add_argument("--package-presets", nargs=2, metavar=("STATIC", "SHARED"),
                        help="run the package consumer test presets from the extracted archive")
    args = parser.parse_args()
    verify(args.output_dir.resolve(), args.ref, args.version, args.package_presets, args.staged_archive)
