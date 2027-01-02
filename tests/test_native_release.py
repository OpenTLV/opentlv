"""Exercise the twelve-archive release gate and draft retry using local fixtures."""

import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from test_native_package_contract import contract, fixture, REVISION, write_archive
from test_release_assets import ReleasesAPI, fixture_checksums, release_assets, write_archive as write_source


class NativeRelease(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        self.inputs = self.work / "inputs"
        self.output = self.work / "release"
        self.version = "0.4.0"
        source = self.inputs / "fixed-tlv-source"
        source.mkdir(parents=True)
        archive = write_source(source, REVISION, "opentlv-0.4.0").rename(source / release_assets.archive_name(self.version))
        fixture_checksums(source, self.version, REVISION, archive)
        for name, root, (system, arch, linkage) in contract.packages():
            target = f"{system}-{arch}"
            producer = "linux" if system == "linux" else target
            archive = self.inputs / ("opentlv-native-" + producer) / name
            archive.parent.mkdir(exist_ok=True)
            files, manifest = fixture(system, arch, linkage)
            write_archive(archive, root, files, manifest)
            path = self.inputs / ("qualification-" + target) / "results.json"
            path.parent.mkdir(exist_ok=True)
            report = json.loads(path.read_text()) if path.exists() else dict(source_sha=REVISION, target=target, archives={})
            prefix = "C:/moved prefix/" + root if system == "windows" else "/moved prefix/" + root
            binaries = [prefix + "/" + key for key, data in files.items() if isinstance(data, bytes)
                        and (key.endswith(".dll") or (system != "windows" and key.startswith("lib/libopentlv_")))]
            runtime = {"macos": "15.8", "deployment_target": "11.0", "glibc": "2.28", "vcruntime": "14.44.35207"}
            consumers = [dict(prefix=prefix, runtime=runtime, language=lang, exit_code=0, pointer_bits=32 if arch == "x86" else 64,
                              loaded=binaries if linkage == "shared" else [], stdout=["smoke"])
                         for lang in ("C", "CXX")]
            report["archives"][name] = dict(sha256=release_assets.sha256(archive), consumers=consumers)
            path.write_text(json.dumps(report))

    def test_verify_stage_read_back_and_finalize_all_assets(self):
        digests = release_assets.assemble(self.inputs, self.output, self.version, REVISION)
        self.assertEqual(len(digests), 13)
        self.assertEqual(len((self.output / "SHA256SUMS").read_text().splitlines()), 12)
        repo = "example/opentlv"
        release = dict(id=42, tag_name="v0.4.0", name="OpenTLV", draft=True, body="Notes", prerelease=False)
        remote = ReleasesAPI(repo, release, "a" * 40)
        receipt = {**release, "tag_oid": remote.oid}
        first = next(self.output.glob("*.zip"))
        remote.upload(first)
        initial_id = remote.assets[first.name]["id"]
        with patch.object(release_assets, "api", remote.api), patch.object(release_assets, "download_asset", remote.download):
            downloaded = self.work / "read-back"
            release_assets.stage_or_finalize(self.output, self.version, repo, receipt, digests, downloaded)
            self.assertEqual(release_assets.verify(downloaded, self.version, REVISION), digests)
            release_assets.stage_or_finalize(downloaded, self.version, repo, receipt, digests, None)
            release_assets.stage_or_finalize(downloaded, self.version, repo, receipt, digests, None)
        self.assertEqual(remote.assets[first.name]["id"], initial_id)
        self.assertEqual(remote.writes.count("publish"), 1)
        self.assertEqual(set(remote.assets), set(digests))

    def test_missing_native_assets_or_mismatched_execution_evidence_block_release(self):
        source = self.inputs / "fixed-tlv-source"
        with self.assertRaisesRegex(ValueError, "expected only"):
            release_assets.verify(source, self.version, REVISION)
        path = self.inputs / "qualification-linux-arm64/results.json"
        report = json.loads(path.read_text())
        record = next(iter(report["archives"].values()))
        for update in ({"sha256": "0" * 64}, {"consumers": record["consumers"][:1]}):
            with patch.dict(record, update):
                path.write_text(json.dumps(report))
                with self.assertRaisesRegex(ValueError, "receipts differ"):
                    release_assets.assemble(self.inputs, self.output, self.version, REVISION)
                self.assertFalse(self.output.exists())
        for update in ({"exit_code": 1}, {"pointer_bits": 32}, {"stdout": []}, {"loaded": ["/outside/lib.so"]}, {"runtime": {"glibc": "2.39"}}):
            with patch.dict(record["consumers"][0], update):
                path.write_text(json.dumps(report))
                with self.assertRaisesRegex(ValueError, "execution evidence"):
                    release_assets.assemble(self.inputs, self.output, self.version, REVISION)
