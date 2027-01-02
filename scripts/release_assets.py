"""Stage, read back and finalize the qualified assets by verified release ID."""

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath, PureWindowsPath
import re
import shutil
import subprocess
import tarfile
import tempfile
from urllib.parse import quote

import native_package_contract as contract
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


def amalgamation_name(version):
    return f"opentlv-{version}-amalgamation.tar.gz"


def write_checksums(*archives):
    """Write one sha256sum record per archive in filename order."""
    checksums = archives[0].parent / CHECKSUMS
    records = "".join(f"{sha256(path)}  {path.name}\n" for path in sorted(archives))
    checksums.write_bytes(records.encode("ascii"))
    return checksums


def verify(directory, version, sha, *, source_only=False):
    """Check the archive against SHA256SUMS and the candidate, and return asset digests."""
    if not COMMIT.fullmatch(sha):
        raise ValueError(f"expected a full lowercase commit SHA, got {sha!r}")
    native = set()
    if not source_only and re.split(r"[-+]", version, maxsplit=1)[0] == contract.SCHEMA["properties"]["version"]["const"]:
        native = {name for name, _, _ in contract.packages()}
    names = sorted([archive_name(version), amalgamation_name(version), *native])
    found = sorted(path.name for path in directory.iterdir())
    if found != sorted([CHECKSUMS, *names]):
        raise ValueError(f"{directory}: expected only {CHECKSUMS} and {names}, found {found}")

    lines = (directory / CHECKSUMS).read_bytes().decode("ascii").split("\n")
    entries = [CHECKSUM_LINE.fullmatch(line) for line in lines[:-1]]
    if lines[-1] or not all(entries) or [entry[2] for entry in entries] != names:
        raise ValueError(f"{CHECKSUMS} must contain exactly one line for each of {names} in order")
    digests = {CHECKSUMS: sha256(directory / CHECKSUMS)}
    for expected, name in (entry.groups() for entry in entries):
        actual = sha256(directory / name)
        if actual != expected:
            raise ValueError(f"{name}: SHA-256 {actual} differs from {CHECKSUMS} ({expected})")
        if name in native:
            contract.verify(directory / name, sha)
            digests[name] = actual
            continue
        prefix = f"opentlv-{version}" if name == archive_name(version) else name[:-len(".tar.gz")]
        with tarfile.open(directory / name, "r:gz") as package:
            commit = package.pax_headers.get("comment")
            if commit != sha:
                raise ValueError(f"{name}: built from commit {commit}, expected {sha}")
            for member in package:
                if member.name != prefix and not member.name.startswith(prefix + "/"):
                    raise ValueError(f"{name}: member {member.name} is outside {prefix}/")
        digests[name] = actual
    return digests


def check_execution(archive, manifest, row):
    target = manifest["target"]
    system = target["os"]
    path_type = PureWindowsPath if system == "windows" else PurePosixPath
    prefix = path_type(row["prefix"])
    # Resolve fully loaded paths against the payload's regular library members.
    # This includes the versioned binary when the Unix linker name is a symlink.
    expected = set()
    if manifest["linkage"] == "shared":
        for name, entry in manifest["files"].items():
            if entry["type"] != "file":
                continue
            if (system == "windows" and name.endswith(".dll")) or (
                    system != "windows" and name.startswith("lib/libopentlv_")):
                expected.add(prefix / name)
    runtime = row["runtime"]
    if system == "linux":
        runtime_ok = runtime.get("glibc") == target["glibc_min"]
    elif system == "macos":
        runtime_ok = (runtime.get("macos", "").split(".")[0] == "15"
                      and runtime.get("deployment_target") == target["deployment_target"])
    else:
        runtime_ok = tuple(map(int, runtime["vcruntime"].split("."))) >= tuple(map(int, target["redist_min"].split(".")))
    if (row["exit_code"] != 0 or row["pointer_bits"] != (32 if target["arch"] == "x86" else 64)
            or not prefix.is_absolute() or {path_type(path) for path in row["loaded"]} != expected
            or not row["stdout"] or not runtime_ok):
        raise ValueError(f"{archive.name}: incomplete {row['language']} execution evidence")


def assemble(inputs, directory, version, sha):
    """Match native execution receipts to the producer archives before selecting release bytes."""
    source = inputs / "fixed-tlv-source"
    source_digests = verify(source, version, sha, source_only=True)
    archives = {source / name: digest for name, digest in source_digests.items() if name != CHECKSUMS}
    for name, _, (os_name, arch, _) in contract.packages():
        target = f"{os_name}-{arch}"
        producer = "linux" if os_name == "linux" else target
        archive = inputs / f"opentlv-native-{producer}" / name
        report = json.loads((inputs / f"qualification-{target}" / "results.json").read_text(encoding="utf-8"))
        record = report["archives"][name]
        if (report["source_sha"] != sha or report["target"] != target
                or [row["language"] for row in record["consumers"]] != ["C", "CXX"]):
            raise ValueError(f"{name}: receipts differ from the selected candidate")
        manifest = contract.verify(archive, sha)
        for row in record["consumers"]:
            check_execution(archive, manifest, row)
        archives[archive] = record["sha256"]
    directory.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory.parent) as temporary:
        stage = Path(temporary) / "assets"
        stage.mkdir()
        for archive, expected in archives.items():
            copy = stage / archive.name
            shutil.copyfile(archive, copy)
            if sha256(copy) != expected:
                raise ValueError(f"{archive.name}: receipts differ from the selected bytes")
        write_checksums(*stage.iterdir())
        digests = verify(stage, version, sha)
        stage.rename(directory)
    return digests


def api(endpoint, *args):
    return json.loads(subprocess.check_output(["gh", "api", endpoint, *args]))


def download_asset(repo, asset_id, path):
    with path.open("xb") as stream:
        subprocess.run(["gh", "api", f"repos/{repo}/releases/assets/{asset_id}",
                        "-H", "Accept: application/octet-stream"], stdout=stream, check=True)


def release_state(endpoint, receipt):
    release = api(endpoint)
    for field in ("id", "tag_name", "name", "body", "prerelease"):
        if release[field] != receipt[field]:
            raise ValueError(f"release {receipt['id']} differs in {field}")
    if type(release["draft"]) is not bool or (release["draft"] and not receipt["draft"]):
        raise ValueError("unexpected draft state")
    return release["draft"]


def asset_ids(endpoint, digests):
    ids = {}
    for page in api(endpoint + "/assets?per_page=100", "--paginate", "--slurp"):
        for asset in page:
            name = asset["name"]
            if name in ids or name not in digests:
                raise ValueError(f"unexpected or duplicate release asset {name}")
            if asset["state"] != "uploaded" or asset["digest"] != "sha256:" + digests[name]:
                raise ValueError(f"asset {name} does not match its verified digest")
            if type(asset["id"]) is not int or asset["id"] <= 0:
                raise ValueError(f"invalid asset ID for {name}")
            ids[name] = asset["id"]
    return ids


def check_tag(repo, receipt, version):
    tag = "v" + version
    ref = api(f"repos/{repo}/git/ref/tags/{quote(tag, safe='')}")
    if (receipt["tag_name"] != tag or ref["ref"] != "refs/tags/" + tag
            or ref["object"]["type"] != "tag" or ref["object"]["sha"] != receipt["tag_oid"]):
        raise ValueError(f"signed tag {tag} changed")


def check_downloads(repo, ids, digests, directory):
    for name, asset_id in ids.items():
        path = directory / name
        download_asset(repo, asset_id, path)
        if sha256(path) != digests[name]:
            raise ValueError(f"{name}: downloaded bytes differ from Full")


def stage_or_finalize(directory, version, repo, receipt, digests, read_back):
    """Only staging may upload. Only finalization may publish a verified draft."""
    release_id = receipt["id"]
    if type(release_id) is not int or release_id <= 0:
        raise ValueError("invalid release ID")
    endpoint = f"repos/{repo}/releases/{release_id}"
    check_tag(repo, receipt, version)
    draft = release_state(endpoint, receipt)
    ids = asset_ids(endpoint, digests)
    if read_back is not None and draft:
        for name in sorted(digests.keys() - ids.keys()):
            if not release_state(endpoint, receipt):
                raise ValueError("draft was published before upload")
            path = directory / name
            api(f"https://uploads.github.com/{endpoint}/assets?name={quote(name, safe='')}",
                "--method", "POST", "--input", str(path), "-H", "Content-Type: application/octet-stream",
                "-H", f"Content-Length: {path.stat().st_size}")
        ids = asset_ids(endpoint, digests)
    if ids.keys() != digests.keys():
        raise ValueError(f"missing release assets: {sorted(digests.keys() - ids.keys())}")
    if read_back is not None:
        read_back.mkdir(parents=True)
        check_downloads(repo, ids, digests, read_back)
        return

    with tempfile.TemporaryDirectory() as temporary:
        check_downloads(repo, ids, digests, Path(temporary))
    if asset_ids(endpoint, digests) != ids:
        raise ValueError("release assets changed during final verification")
    check_tag(repo, receipt, version)
    if release_state(endpoint, receipt):
        api(endpoint, "--method", "PATCH", "-F", "draft=false")
    if release_state(endpoint, receipt) or asset_ids(endpoint, digests) != ids:
        raise ValueError("could not confirm published release and asset IDs")
    check_tag(repo, receipt, version)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("verify-source", "assemble", "verify", "stage", "finalize"))
    parser.add_argument("--dir", required=True, type=Path, help="directory for the selected archives and SHA256SUMS")
    parser.add_argument("--sha", required=True, help="full candidate commit SHA")
    parser.add_argument("--version", help="full release version (default: candidate CMake version)")
    parser.add_argument("--repo", help="OWNER/REPOSITORY of the release")
    parser.add_argument("--inputs", type=Path, help="downloaded producer artifacts and qualification reports")
    parser.add_argument("--receipt", type=Path, help="verified shared publisher JSON result")
    parser.add_argument("--read-back", type=Path, help="new directory for the staged download")
    args = parser.parse_args()
    if (args.command == "assemble") != (args.inputs is not None):
        parser.error("--inputs is required exclusively for assemble")
    if args.command in ("stage", "finalize") and not (args.repo and args.receipt):
        parser.error("stage and finalize require --repo and --receipt")
    if (args.command == "stage") != (args.read_back is not None):
        parser.error("--read-back is required exclusively for stage")
    try:
        version = release_version(args.sha, args.version)
        if args.command == "assemble":
            digests = assemble(args.inputs, args.dir, version, args.sha)
        else:
            digests = verify(args.dir, version, args.sha, source_only=args.command == "verify-source")
        if args.command in ("stage", "finalize"):
            receipt = json.loads(args.receipt.read_text(encoding="utf-8"))
            stage_or_finalize(args.dir, version, args.repo, receipt, digests, args.read_back)
    except (KeyError, OSError, ValueError, tarfile.TarError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")
    for name, digest in sorted(digests.items()):
        print(f"{digest}  {name}")


if __name__ == "__main__":
    main()
