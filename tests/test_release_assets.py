"""Check release asset verification and attachment without GitHub access."""

import hashlib
import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import release_assets
from release_assets import CHECKSUMS, archive_name, attach, verify, write_checksums


VERSION = "0.1.0-rc.1"
SHA = "a" * 40
OTHER_SHA = "b" * 40
NAME = archive_name(VERSION)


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
        write_checksums(write_archive(self.directory, **archive))

    def assert_rejected(self, message):
        with self.assertRaisesRegex(ValueError, message):
            verify(self.directory, VERSION, SHA)

    def test_accepts_matching_archive_and_checksums(self):
        self.assets()
        digests = verify(self.directory, VERSION, SHA)
        archive = (self.directory / NAME).read_bytes()
        self.assertEqual(digests[NAME], hashlib.sha256(archive).hexdigest())
        self.assertEqual((self.directory / CHECKSUMS).read_text(encoding="ascii"),
                         f"{digests[NAME]}  {NAME}\n")

    def test_rejects_altered_archive(self):
        self.assets()
        archive = self.directory / NAME
        data = bytearray(archive.read_bytes())
        data[-1] ^= 1
        archive.write_bytes(bytes(data))
        self.assert_rejected("differs from SHA256SUMS")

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
        for content in ["", original * 2, original.rstrip("\n"), f"{digest} *{NAME}\n",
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


class AttachTests(unittest.TestCase):
    """Simulate the Releases API that the gh commands would reach."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        write_checksums(write_archive(self.directory))
        self.digests = verify(self.directory, VERSION, SHA)
        self.assets = {}
        self.uploads = []
        self.drop_uploads = False
        patcher = patch.object(release_assets, "run", side_effect=self.gh)
        patcher.start()
        self.addCleanup(patcher.stop)

    def gh(self, *args):
        if args[:2] == ("gh", "api"):
            self.assertEqual(args[2], f"repos/example/opentlv/releases/tags/v{VERSION}")
            return json.dumps({"assets": list(self.assets.values())})
        self.assertEqual(args[:4], ("gh", "release", "upload", f"v{VERSION}"))
        self.assertEqual(args[-2:], ("--repo", "example/opentlv"))
        for path in map(Path, args[4:-2]):
            self.uploads.append(path.name)
            if not self.drop_uploads:
                self.add_asset(path.name, hashlib.sha256(path.read_bytes()).hexdigest())
        return ""

    def add_asset(self, name, digest, state="uploaded"):
        self.assets[name] = {"name": name, "state": state, "digest": "sha256:" + digest}

    def attach(self):
        attach(self.directory, VERSION, "example/opentlv", self.digests)

    def test_uploads_missing_assets_once(self):
        self.attach()
        self.assertEqual(sorted(self.uploads), sorted(self.digests))
        self.attach()
        self.assertEqual(len(self.uploads), 2)

    def test_retry_uploads_only_the_missing_asset(self):
        self.add_asset(NAME, self.digests[NAME])
        self.attach()
        self.assertEqual(self.uploads, [CHECKSUMS])

    def test_rejects_conflicting_asset(self):
        self.add_asset(NAME, "0" * 64)
        with self.assertRaisesRegex(ValueError, f"asset {NAME} does not match"):
            self.attach()
        self.assertEqual(self.uploads, [])

    def test_rejects_incomplete_upload(self):
        self.add_asset(NAME, self.digests[NAME], state="starter")
        with self.assertRaisesRegex(ValueError, "does not match"):
            self.attach()

    def test_rejects_unexpected_asset(self):
        self.add_asset("opentlv-0.1.0-source.zip", "0" * 64)
        with self.assertRaisesRegex(ValueError, "unexpected Release assets"):
            self.attach()

    def test_requires_uploaded_assets_to_appear(self):
        self.drop_uploads = True
        with self.assertRaisesRegex(ValueError, "still missing"):
            self.attach()


if __name__ == "__main__":
    unittest.main()
