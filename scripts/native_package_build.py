"""Common staging, reproducibility and relocation checks for native packages."""

import filecmp
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

import native_package_contract as contract

ROOT = contract.ROOT
sys.path.insert(0, str(ROOT / "tests"))
from check_cmake_package import check_install_tree


def clean_revision(source, revision):
    def git(*args):
        return subprocess.check_output(["git", "-C", source, *args], text=True).strip()

    if git("rev-parse", "--verify", "HEAD") != revision or git("status", "--porcelain", "--untracked-files=all"):
        raise ValueError(f"{source}: expected a clean checkout of {revision}")
    print(f"Verified clean checkout {revision} at {source}", flush=True)


def stage_examples(source, prefix, version):
    for name, lang, standard, filename, deps in (
            ("c99", "C", 99, "ber.c", "OpenTLV::ber OpenTLV::format_io"),
            ("cpp17", "CXX", 17, "document.cpp", "OpenTLV::document")):
        dest = prefix / "share/OpenTLV/examples" / name
        dest.mkdir(parents=True)
        shutil.copyfile(source / "examples" / filename, dest / filename)
        project = f"""cmake_minimum_required(VERSION 3.15)
project(OpenTLVExample LANGUAGES {lang})
find_package(OpenTLV {version} EXACT CONFIG REQUIRED)
add_executable(example {filename})
set_target_properties(example PROPERTIES {lang}_STANDARD {standard} {lang}_STANDARD_REQUIRED YES {lang}_EXTENSIONS OFF)
target_link_libraries(example PRIVATE {deps})
enable_testing()
add_test(NAME example COMMAND example)
"""
        (dest / "CMakeLists.txt").write_bytes(project.encode("utf-8"))


def stage_public_files(source, build, prefix, revision, version):
    clean_revision(source, revision)
    stage_examples(source, prefix, version)
    check_install_tree(prefix, (source, build, prefix))
    for installed in (prefix / "include").rglob("*"):
        if installed.is_file() and installed.read_bytes() != (source / installed.relative_to(prefix)).read_bytes():
            raise ValueError(f"installed header differs from the candidate: {installed}")
    if (prefix / "share/licenses/OpenTLV/LICENSE").read_bytes() != (source / "LICENSE").read_bytes():
        raise ValueError("installed license differs from the candidate")


def manifest_members(prefix, manifest):
    records = {}
    paths = []
    for path in prefix.rglob("*"):
        if path.is_symlink():
            target = os.readlink(path)
            record = {"type": "symlink", "target": target}
            payload = target.encode("utf-8")
        elif path.is_file():
            record = {"type": "file"}
            payload = path.read_bytes()
        else:
            continue
        record["sha256"] = hashlib.sha256(payload).hexdigest()
        records[path.relative_to(prefix).as_posix()] = record
        paths.append(path)
    manifest["files"] = records
    path = prefix / contract.MANIFEST
    path.write_bytes((json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8"))
    return sorted([*paths, path], key=lambda p: p.relative_to(prefix).as_posix())


def write_tar_archive(prefix, archive, manifest):
    members = manifest_members(prefix, manifest)
    root = archive.name[:-len(".tar.gz")]
    with archive.open("wb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w", format=tarfile.GNU_FORMAT) as tar:
            for path in members:
                entry = tarfile.TarInfo(root + "/" + path.relative_to(prefix).as_posix())
                if path.is_symlink():
                    entry.type = tarfile.SYMTYPE
                    entry.linkname = os.readlink(path)
                    entry.mode = 0o777
                    tar.addfile(entry)
                else:
                    entry.mode = 0o644
                    entry.size = path.stat().st_size
                    with path.open("rb") as stream:
                        tar.addfile(entry, stream)


def package_pair(system, arch, revision, output, build_archive, check_relocated):
    if not re.fullmatch(r"[a-f0-9]{40}", revision):
        raise ValueError("--source-sha must be a full Git commit SHA")
    output.mkdir(parents=True, exist_ok=True)
    variants = [(name, root, linkage) for name, root, (os_name, cpu, linkage) in contract.packages()
                if os_name == system and cpu == arch]
    with tempfile.TemporaryDirectory(dir=output) as pending:
        for attempt in ("first", "repeat"):
            with tempfile.TemporaryDirectory(prefix=attempt) as producer:
                work = Path(producer).resolve()
                source = work / "src"
                subprocess.run(["git", "clone", "--quiet", "--shared", "--no-checkout", ROOT, source],
                               check=True)
                subprocess.run(["git", "-C", source, "config", "core.autocrlf", "false"], check=True)
                subprocess.run(["git", "-C", source, "checkout", "--quiet", "--detach", revision], check=True)
                clean_revision(source, revision)
                for name, root, linkage in variants:
                    archive = work / name
                    build_archive(work / linkage, source, archive, linkage=linkage)
                    contract.verify(archive, revision)
                    candidate = Path(pending) / name
                    if attempt == "first":
                        shutil.copyfile(archive, candidate)
                    elif not filecmp.cmp(archive, candidate, shallow=False):
                        first_manifest, first_files = contract.inventory(candidate, root)
                        other_manifest, other_files = contract.inventory(archive, root)
                        changed = [p for p in first_files if first_files[p] != other_files.get(p)]
                        if first_manifest != other_manifest:
                            changed.append(contract.MANIFEST)
                        raise ValueError(f"{name}: independent builds differ in {changed}")
        # Inspect the archived install after both producer paths have gone away.
        with tempfile.TemporaryDirectory() as temporary:
            # CMake expands Windows 8.3 aliases when recording the selected package.
            consumer = Path(temporary).resolve()
            for name, root, linkage in variants:
                archive = Path(pending) / name
                extracted = consumer / "extracted"
                moved = consumer / "moved prefix" / root
                shutil.unpack_archive(archive, extracted)  # verified member paths and link targets
                moved.parent.mkdir(exist_ok=True)
                (extracted / root).rename(moved)
                check_relocated(moved, consumer / linkage, linkage=linkage)
        for name, _, _ in variants:
            candidate = Path(pending) / name
            print(f"{hashlib.sha256(candidate.read_bytes()).hexdigest()}  {name}", flush=True)
            candidate.replace(output / name)
