"""Check release asset verification and attachment without GitHub access."""

import hashlib
import io
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import release_assets
from package_amalgamation import write_archive as write_amalgamation
from release_assets import CHECKSUMS, archive_name, stage_or_finalize, verify, write_checksums


VERSION = "0.1.0-rc.1"
SHA = "a" * 40
OTHER_SHA = "b" * 40
NAME = archive_name(VERSION)
AMALGAMATION = release_assets.amalgamation_name(VERSION)


def fixture_checksums(directory, version, commit, source):
    standalone = directory / release_assets.amalgamation_name(version)
    write_amalgamation(standalone, {"LICENSE": b"MIT License\n"}, commit)
    return write_checksums(source, standalone)


def write_archive(directory, commit=SHA, root=f"opentlv-{VERSION}"):
    archive = directory / NAME
    with tarfile.open(archive, "w:gz", format=tarfile.PAX_FORMAT,
                      pax_headers={"comment": commit}) as package:
        directory_entry = tarfile.TarInfo(root)
        directory_entry.type = tarfile.DIRTYPE
        package.addfile(directory_entry)
        data = b"MIT License\n"
        member = tarfile.TarInfo(f"{root}/LICENSE")
        member.size = len(data)
        package.addfile(member, io.BytesIO(data))
    return archive


class VerifyTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)

    def assets(self, **archive):
        fixture_checksums(self.directory, VERSION, SHA, write_archive(self.directory, **archive))

    def assert_rejected(self, message):
        with self.assertRaisesRegex(ValueError, message):
            verify(self.directory, VERSION, SHA)

    def test_accepts_matching_archive_and_checksums(self):
        self.assets()
        digests = verify(self.directory, VERSION, SHA)
        archive = (self.directory / NAME).read_bytes()
        self.assertEqual(digests[NAME], hashlib.sha256(archive).hexdigest())
        self.assertEqual((self.directory / CHECKSUMS).read_text(encoding="ascii"),
                         f"{digests[AMALGAMATION]}  {AMALGAMATION}\n{digests[NAME]}  {NAME}\n")

    def test_rejects_altered_archive(self):
        self.assets()
        for name in (NAME, AMALGAMATION):
            with self.subTest(name=name):
                archive = self.directory / name
                original = archive.read_bytes()
                archive.write_bytes(original + b"damaged")
                self.assert_rejected("differs from SHA256SUMS")
                archive.write_bytes(original)

    def test_rejects_archive_from_another_commit(self):
        self.assets(commit=OTHER_SHA)
        self.assert_rejected(f"built from commit {OTHER_SHA}, expected {SHA}")

    def test_rejects_members_outside_the_versioned_root(self):
        self.assets(root="opentlv-0.1.0")
        self.assert_rejected("is outside")

    def test_rejects_mismatched_checksum_entries(self):
        self.assets()
        checksums = self.directory / CHECKSUMS
        original = checksums.read_text(encoding="ascii")
        digest = original.split()[0]
        for content in ["", original * 2, original.splitlines(True)[1], original.rstrip("\n"), f"{digest} *{NAME}\n",
                        f"{digest}  opentlv-0.1.0-source.tar.gz\n", original.upper()]:
            with self.subTest(content=content):
                checksums.write_text(content, encoding="ascii")
                self.assert_rejected("must contain exactly one line")

    def test_rejects_missing_or_extra_files(self):
        self.assets()
        (self.directory / "notes.txt").write_text("extra\n", encoding="ascii")
        self.assert_rejected("expected only")
        (self.directory / "notes.txt").unlink()
        (self.directory / CHECKSUMS).unlink()
        self.assert_rejected("expected only")

    def test_rejects_short_commit(self):
        self.assets()
        with self.assertRaisesRegex(ValueError, "full lowercase commit SHA"):
            verify(self.directory, VERSION, SHA[:12])


class ReleasesAPI:
    """Simulate the documented release, upload and binary download endpoints."""

    def __init__(self, repo, release, oid):
        self.repo = repo
        self.release = release
        self.oid = oid
        self.endpoint = f"repos/{repo}/releases/{release['id']}"
        self.assets = {}
        self.contents = {}
        self.writes = []

    def upload(self, path):
        data = path.read_bytes()
        asset_id = len(self.assets) + 10
        self.contents[asset_id] = data
        self.assets[path.name] = {
            "id": asset_id, "name": path.name, "state": "uploaded",
            "digest": "sha256:" + hashlib.sha256(data).hexdigest(),
        }

    def api(self, endpoint, *args):
        if endpoint == self.endpoint:
            if args:
                assert args == ("--method", "PATCH", "-F", "draft=false")
                assert self.release["draft"]
                self.writes.append("publish")
                self.release["draft"] = False
            return self.release
        if endpoint == self.endpoint + "/assets?per_page=100":
            assert args == ("--paginate", "--slurp")
            return [list(self.assets.values())]
        tag = self.release["tag_name"]
        if endpoint == f"repos/{self.repo}/git/ref/tags/{tag}":
            return {"ref": "refs/tags/" + tag, "object": {"type": "tag", "sha": self.oid}}
        path = Path(args[args.index("--input") + 1])
        assert endpoint == f"https://uploads.github.com/{self.endpoint}/assets?name={path.name}"
        assert self.release["draft"] and path.name not in self.assets
        self.writes.append(path.name)
        self.upload(path)
        return self.assets[path.name]

    def download(self, repo, asset_id, path):
        assert repo == self.repo
        path.write_bytes(self.contents[asset_id])


class DraftTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name) / "full"
        self.directory.mkdir()
        self.download = self.directory.parent / "download"
        fixture_checksums(self.directory, VERSION, SHA, write_archive(self.directory))
        self.digests = verify(self.directory, VERSION, SHA)
        release = {"id": 42, "tag_name": "v" + VERSION, "name": "OpenTLV " + VERSION,
                   "body": "Release notes", "prerelease": True, "draft": True}
        self.remote = ReleasesAPI("example/opentlv", release, "c" * 40)
        self.receipt = {**release, "tag_oid": self.remote.oid}
        self.enterContext(patch.object(release_assets, "api", self.remote.api))
        self.enterContext(patch.object(release_assets, "download_asset", self.remote.download))

    def stage(self):
        stage_or_finalize(self.directory, VERSION, self.remote.repo, self.receipt, self.digests, self.download)

    def finalize(self):
        stage_or_finalize(self.download, VERSION, self.remote.repo, self.receipt, self.digests, None)

    def test_partial_draft_then_publish_and_retry(self):
        self.remote.upload(self.directory / NAME)
        self.stage()
        self.assertEqual(self.remote.writes, [CHECKSUMS, AMALGAMATION])
        self.assertEqual(verify(self.download, VERSION, SHA), self.digests)
        self.finalize()
        self.receipt["draft"] = False
        self.download = self.download.with_name("retry")
        self.stage()
        self.finalize()
        self.assertEqual(self.remote.writes, [CHECKSUMS, AMALGAMATION, "publish"])

    def test_corrupt_bytes_despite_matching_metadata(self):
        self.remote.upload(self.directory / NAME)
        self.remote.contents[10] += b"damaged"
        with self.assertRaisesRegex(ValueError, "downloaded bytes differ"):
            self.stage()
        self.assertTrue(self.remote.release["draft"])

    def test_missing_published_asset_is_never_uploaded(self):
        self.remote.release["draft"] = False
        with self.assertRaisesRegex(ValueError, "missing release assets"):
            self.stage()
        self.assertEqual(self.remote.writes, [])

    def test_asset_corrupted_after_consumers_blocks_publication(self):
        self.stage()
        self.remote.contents[self.remote.assets[NAME]["id"]] += b"damaged"
        with self.assertRaisesRegex(ValueError, "downloaded bytes differ"):
            self.finalize()
        self.assertTrue(self.remote.release["draft"])

    def test_finalize_rechecks_release_tag_and_assets(self):
        self.stage()
        for field in ("id", "name", "body", "prerelease"):
            with self.subTest(field=field), patch.dict(self.remote.release, {field: None}):
                with self.assertRaisesRegex(ValueError, field):
                    self.finalize()
        with patch.object(self.remote, "oid", "e" * 40), self.assertRaisesRegex(ValueError, "signed tag"):
            self.finalize()
        for field, value in [("digest", "sha256:" + "0" * 64), ("state", "starter"),
                             ("name", CHECKSUMS), ("name", "extra")]:
            with self.subTest(field=field, value=value), patch.dict(self.remote.assets[NAME], {field: value}):
                with self.assertRaises(ValueError):
                    self.finalize()
        del self.remote.assets[CHECKSUMS]
        with self.assertRaisesRegex(ValueError, "missing release assets"):
            self.finalize()
        self.assertTrue(self.remote.release["draft"])


if __name__ == "__main__":
    unittest.main()
