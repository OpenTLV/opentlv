"""Exercise candidate preparation and signed publication with local test identities."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
REPOSITORY = "example/opentlv"


def rehearse(tools):
    # The pinned organization fixture owns the temporary key, local Git origin,
    # and in-memory Releases API used by its publisher tests.
    sys.path[:0] = [str(tools / "tests"), str(tools)]
    from test_publish_release import PublishTests, command, publisher
    from test_release_assets import ReleasesAPI, fixture_checksums, release_assets

    class ReleaseRehearsal(PublishTests):
        def commit_candidate(self, changelog):
            Path("CHANGELOG.md").write_text(changelog, encoding="utf-8")
            command("git", "add", "--", "scripts", "CMakeLists.txt", "CHANGELOG.md")
            command("git", "commit", "-m", "Prepare candidate")
            return command("git", "rev-parse", "HEAD")

        def prepare(self, version, sha):
            return subprocess.run(
                [sys.executable, "-B", "scripts/prepare_release.py", "--tools", str(tools),
                 "--version", version, "--sha", sha, "--notes", str(self.notes.resolve())],
                capture_output=True, text=True,
            )

        def stage_release(self, version, sha, receipt, fingerprint=None):
            argv = ["publish_release", "--version", version, "--sha", sha, "--display-name", "OpenTLV",
                    "--fingerprint", fingerprint or self.fingerprint, "--notes", str(self.notes),
                    "--stage-result", str(receipt)]
            with patch.object(sys, "argv", argv):
                publisher.main()
            return json.loads(receipt.read_text(encoding="utf-8"))

        def recover_draft(self, version, sha, receipt_path):
            tag = "v" + version
            previous = len(self.releases)
            self.interrupted = {"lookup"}
            with self.assertRaisesRegex(SystemExit, "repository unavailable"):
                self.stage_release(version, sha, receipt_path)
            self.assertIsNone(publisher.remote_tag(tag))
            self.assertEqual(len(self.releases), previous)

            self.interrupted = {"push", "before create"}
            with self.assertRaisesRegex(SystemExit, "could not reach GitHub"):
                self.stage_release(version, sha, receipt_path)
            oid = publisher.remote_tag(tag)
            self.assertIsNotNone(oid)
            self.assertEqual(len(self.releases), previous)

            self.interrupted.clear()
            with self.assertRaisesRegex(SystemExit, "signature"):
                self.stage_release(version, sha, receipt_path, fingerprint="0" * 40)
            self.assertEqual(publisher.remote_tag(tag), oid)
            self.assertEqual(len(self.releases), previous)

            self.interrupted = {"after create"}
            receipt = self.stage_release(version, sha, receipt_path)
            self.interrupted.clear()
            self.assertEqual(receipt["tag_oid"], oid)
            self.assertEqual(len(self.releases), previous + 1)
            self.assertTrue(self.releases[-1]["draft"])
            with patch.dict(self.releases[-1], body="other notes"):
                with self.assertRaisesRegex(SystemExit, "differs in body"):
                    self.stage_release(version, sha, receipt_path)
                self.assertEqual(self.releases[-1]["body"], "other notes")
            self.assertEqual(self.stage_release(version, sha, receipt_path), receipt)
            return receipt

        def recover_assets(self, version, sha, full, receipt, receipt_path):
            digests = release_assets.verify(full, version, sha)
            remote = ReleasesAPI(REPOSITORY, self.releases[-1], receipt["tag_oid"])

            def lost_response(endpoint, *args):
                result = remote.api(endpoint, *args)
                if "--input" in args or "PATCH" in args:
                    raise ConnectionError("response lost after write")
                return result

            def stage(attempt, identity):
                directory = Path(attempt) / version
                release_assets.stage_or_finalize(full, version, REPOSITORY, identity, digests, directory)
                self.assertEqual(release_assets.verify(directory, version, sha), digests)
                return directory

            def finalize(directory, identity):
                release_assets.stage_or_finalize(directory, version, REPOSITORY, identity, digests, None)

            with patch.object(release_assets, "api", remote.api), \
                    patch.object(release_assets, "download_asset", remote.download):
                with patch.object(release_assets, "api", lost_response), self.assertRaises(ConnectionError):
                    stage("partial", receipt)
                self.assertEqual(len(remote.assets), 1)
                partial_asset = next(iter(remote.assets.values())).copy()
                self.assertTrue(remote.release["draft"])
                self.assertEqual(self.stage_release(version, sha, receipt_path), receipt)

                with patch.object(release_assets, "download_asset", side_effect=ConnectionError("offline")), \
                        self.assertRaisesRegex(ConnectionError, "offline"):
                    stage("interrupted-read", receipt)
                self.assertEqual(set(remote.assets), set(digests))
                self.assertEqual(remote.assets[partial_asset["name"]], partial_asset)
                self.assertTrue(remote.release["draft"])
                downloaded = stage("verified", receipt)
                self.assertTrue(remote.release["draft"])

                # Finalization must independently read the assets before the PATCH.
                with patch.object(release_assets, "download_asset", side_effect=ConnectionError("offline")), \
                        self.assertRaisesRegex(ConnectionError, "offline"):
                    finalize(downloaded, receipt)
                self.assertTrue(remote.release["draft"])
                with patch.object(release_assets, "api", lost_response), self.assertRaises(ConnectionError):
                    finalize(downloaded, receipt)
                self.assertFalse(remote.release["draft"])
                finalize(downloaded, receipt)  # Re-run only the failed finalizer.
                confirmed = self.stage_release(version, sha, receipt_path)
                self.assertEqual(confirmed, {**receipt, "draft": False})
                finalize(stage("published-retry", confirmed), confirmed)
            self.assertEqual(remote.writes, [*sorted(digests), "publish"])

        def test_release(self):
            shutil.copytree(ROOT / "scripts", "scripts", ignore=shutil.ignore_patterns("__pycache__"))
            Path("CMakeLists.txt").write_text("project(OpenTLV VERSION 0.1.0 LANGUAGES C)\n",
                                              encoding="utf-8")
            heading = "# Changelog\n\n## [Unreleased]\n\n"
            undated_sha = self.commit_candidate(heading + "### Added\n\n- Details.\n")
            result = self.prepare("0.1.0", undated_sha)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("expected release heading", result.stderr)
            wrong_version_sha = self.commit_candidate(heading + "## [0.2.0] - 2026-01-01\n\n- Details.\n")
            result = self.prepare("0.2.0", wrong_version_sha)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("expected a release version with CMake version 0.1.0", result.stderr)
            history = ""
            links = ""
            base = f"https://github.com/{REPOSITORY}"
            for version, prerelease in [("0.1.0-rc.1", True), ("0.1.0", False)]:
                with self.subTest(version=version):
                    body = f"### Added\n\n- Verify {version} with [CMake](CMakeLists.txt).\n"
                    history = f"## [{version}] - 2026-01-02\n\n{body}\n{history}"
                    url = f"{base}/compare/v0.1.0-rc.1...v{version}" if links else f"{base}/releases/tag/v{version}"
                    links = f"[{version}]: {url}\n" + links
                    sha = self.commit_candidate(heading + history + f"[Unreleased]: {base}/compare/v{version}...HEAD\n" + links)
                    result = self.prepare(version, wrong_version_sha)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn(f"found checkout {sha}", result.stderr)
                    result = self.prepare(version, sha)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    expected = body.replace("(CMakeLists.txt)",
                                            f"(https://github.com/{REPOSITORY}/blob/{sha}/CMakeLists.txt)")
                    self.assertEqual(self.notes.read_bytes().decode(), expected)

                    receipt_path = Path("release.json")
                    receipt = self.recover_draft(version, sha, receipt_path)
                    tag = "v" + version
                    git = ["git", "--git-dir=../remote.git"]
                    payload = command(*git, "cat-file", "tag", tag).splitlines()
                    self.assertEqual(payload[:3], [f"object {sha}", "type commit", f"tag {tag}"])
                    self.assertEqual(command(*git, "rev-parse", tag), receipt["tag_oid"])
                    signature = subprocess.check_output([*git, "verify-tag", "--raw", tag],
                                                        stderr=subprocess.STDOUT, text=True)
                    self.assertIn(f"[GNUPG:] VALIDSIG {self.fingerprint} ", signature)
                    self.assertEqual(self.releases[-1], {
                        "tag_name": tag, "name": "OpenTLV " + version, "body": expected,
                        "prerelease": prerelease, "draft": True, "id": receipt["id"],
                    })
                    full = Path("full") / version
                    command(sys.executable, "-B", "scripts/package_source.py", "--output-dir", str(full),
                            "--ref", sha, "--version", version)
                    fixture_checksums(full, version, sha, full / release_assets.archive_name(version))
                    self.recover_assets(version, sha, full, receipt, receipt_path)
            self.assertEqual(self.creates, 4)  # One failed and one accepted create per version.
            with Path("CHANGELOG.md").open("a", encoding="utf-8") as changelog:
                changelog.write("\n- Uncommitted edit.\n")
            result = self.prepare("0.1.0", sha)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(f"CHANGELOG.md differs from the file committed at {sha}", result.stderr)

    env = {"GIT_ALLOW_PROTOCOL": "file", "GITHUB_REPOSITORY": REPOSITORY,
           "GITHUB_SERVER_URL": "https://github.com"}
    with patch.dict(os.environ, env):
        result = unittest.TextTestRunner(verbosity=2).run(unittest.TestSuite([
            ReleaseRehearsal("test_release"),
            ReleaseRehearsal("test_conflicting_tag_types_names_and_targets"),
        ]))
    if result.skipped:
        raise SystemExit("Release rehearsal requires Git, gpg and gpgconf")
    return result.wasSuccessful()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tools", type=Path, help="pinned OpenTLV/.github checkout")
    args = parser.parse_args()
    sys.exit(0 if rehearse(args.tools.resolve()) else 1)
