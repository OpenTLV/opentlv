"""Verify the Fixed TLV release assets and attach them to the GitHub Release."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tarfile

from package_source import release_version


CHECKSUMS = "SHA256SUMS"
CHECKSUM_LINE = re.compile(r"([0-9a-f]{64})  (\S+)")
COMMIT = re.compile(r"[0-9a-f]{40}|[0-9a-f]{64}")


def archive_name(version):
    return f"opentlv-{version}-source.tar.gz"


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def write_checksums(archive):
    """Write SHA256SUMS for the archive in the sha256sum text format."""
    checksums = archive.parent / CHECKSUMS
    checksums.write_bytes(f"{sha256(archive)}  {archive.name}\n".encode("ascii"))
    return checksums


def verify(directory, version, sha):
    """Check the archive against SHA256SUMS and the candidate, and return asset digests."""
    if not COMMIT.fullmatch(sha):
        raise ValueError(f"expected a full lowercase commit SHA, got {sha!r}")
    name = archive_name(version)
    found = sorted(path.name for path in directory.iterdir())
    if found != sorted([CHECKSUMS, name]):
        raise ValueError(f"{directory}: expected only {name} and {CHECKSUMS}, found {found}")

    lines = (directory / CHECKSUMS).read_bytes().decode("ascii").split("\n")
    entries = [CHECKSUM_LINE.fullmatch(line) for line in lines[:-1]]
    if lines[-1] or len(entries) != 1 or not entries[0] or entries[0][2] != name:
        raise ValueError(f"{CHECKSUMS} must contain exactly one line for {name}")
    expected = entries[0][1]
    actual = sha256(directory / name)
    if actual != expected:
        raise ValueError(f"{name}: SHA-256 {actual} differs from {CHECKSUMS} ({expected})")

    prefix = f"opentlv-{version}"
    with tarfile.open(directory / name, "r:gz") as package:
        # git archive stores the commit ID in the global PAX header.
        commit = package.pax_headers.get("comment")
        if commit != sha:
            raise ValueError(f"{name}: built from commit {commit}, expected {sha}")
        for member in package:
            if member.name != prefix and not member.name.startswith(prefix + "/"):
                raise ValueError(f"{name}: member {member.name} is outside {prefix}/")
    return {name: actual, CHECKSUMS: sha256(directory / CHECKSUMS)}


def run(*args):
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode:
        raise ValueError(f"{' '.join(args[:3])} failed: {result.stderr.strip()}")
    return result.stdout


def release_assets(repo, tag):
    release = json.loads(run("gh", "api", f"repos/{repo}/releases/tags/{tag}"))
    return {asset["name"]: asset for asset in release["assets"]}


def attach(directory, version, repo, digests):
    """Upload missing assets and require every Release asset to match the verified digests."""
    tag = "v" + version
    for final_check in (False, True):
        assets = release_assets(repo, tag)
        unexpected = sorted(assets.keys() - digests.keys())
        if unexpected:
            raise ValueError(f"{tag} has unexpected Release assets: {unexpected}")
        missing = []
        for name, digest in sorted(digests.items()):
            asset = assets.get(name)
            if asset is None:
                missing.append(name)
            elif asset.get("state") != "uploaded" or asset.get("digest") != "sha256:" + digest:
                raise ValueError(f"{tag} asset {name} does not match the verified sha256:{digest}")
        if not missing:
            return
        if final_check:
            raise ValueError(f"{tag} is still missing Release assets: {missing}")
        run("gh", "release", "upload", tag, *(str(directory / name) for name in missing),
            "--repo", repo)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("verify", "attach"),
                        help="verify the assets, or verify and attach them to the Release")
    parser.add_argument("--dir", required=True, type=Path, help="directory with the two assets")
    parser.add_argument("--sha", required=True, help="full candidate commit SHA")
    parser.add_argument("--version", help="full release version (default: candidate CMake version)")
    parser.add_argument("--repo", help="OWNER/REPOSITORY of the Release, required for attach")
    args = parser.parse_args()
    if args.command == "attach" and not args.repo:
        parser.error("attach requires --repo")
    try:
        version = release_version(args.sha, args.version)
        digests = verify(args.dir, version, args.sha)
        if args.command == "attach":
            attach(args.dir, version, args.repo, digests)
    except (OSError, ValueError, tarfile.TarError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")
    for name, digest in sorted(digests.items()):
        print(f"{digest}  {name}")


if __name__ == "__main__":
    main()
