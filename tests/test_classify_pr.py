"""Verify which complete PR comparisons can skip native CI."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from classify_pr import classify, only_prose


class Classification(unittest.TestCase):
    def test_incomplete_or_unrecognized_raw_records(self):
        blob = b"1" * 40
        header = b":100644 100644 " + blob + b" " + blob + b" M\0"
        record = header + b"docs/testing.md\0"
        self.assertTrue(only_prose(record))
        for data in (b"", header, record[:-1], record + header,
                     record + b"unknown\0docs/testing.md\0",
                     header + b"docs/testing.md\nother\0",
                     record.replace(b"100644", b"120000"),
                     record.replace(b"100644", b"100755")):
            with self.subTest(data=data):
                self.assertFalse(only_prose(data))

    def test_unavailable_event_commits(self):
        for revision in ("", "main", "HEAD~1"):
            self.assertEqual(classify(revision, "f" * 40), "native")
        with patch("classify_pr.subprocess.check_output", side_effect=subprocess.CalledProcessError(1, "git")):
            self.assertEqual(classify("a" * 40, "b" * 40), "native")

    def test_git_comparison_from_merge_base(self):
        with tempfile.TemporaryDirectory() as directory:
            original = Path.cwd()
            os.chdir(directory)
            try:
                self.check_git_changes()
            finally:
                os.chdir(original)

    def check_git_changes(self):
        def git(*args):
            return subprocess.check_output(["git", *args], text=True).strip()

        def commit():
            git("add", "-A")
            git("-c", "user.name=CI", "-c", "user.email=ci@example.org",
                "commit", "--no-gpg-sign", "-qm", "test change")
            return git("rev-parse", "HEAD")

        git("init", "-q")
        docs = Path("docs")
        docs.mkdir()
        prose = docs / "testing.md"
        prose.write_text("Test guide\n", encoding="utf-8")
        base = commit()
        Path("base-only.c").write_text("/* main advanced */\n", encoding="utf-8")
        main = commit()
        git("checkout", "-q", "--detach", base)
        self.assertEqual(classify(main, base), "native")  # Empty PR comparison.
        prose.write_text("Updated test guide\n", encoding="utf-8")
        self.assertEqual(classify(main, commit()), "prose")

        renamed = docs / "architecture.md"
        prose.rename(renamed)
        self.assertEqual(classify(main, commit()), "prose")
        before_rename = git("rev-parse", "HEAD")
        coverage = docs / "coverage.md"
        renamed.rename(coverage)
        after_rename = commit()
        self.assertEqual(classify(before_rename, after_rename), "native")
        self.assertEqual(classify(after_rename, before_rename), "native")
        coverage.write_text("| opentlv_read | integration test |\n", encoding="utf-8")
        self.assertEqual(classify(after_rename, commit()), "native")
        coverage.unlink()
        removed = commit()
        self.assertEqual(classify(before_rename, removed), "prose")
        self.assertEqual(classify(after_rename, removed), "native")

        prose.write_text("New guide\n", encoding="utf-8")
        for name in ("source.c", "docs/new.md", "docs/cpp-api.md", "README.md",
                     "CHANGELOG.md", ".github/workflows/pr.yml"):
            path = Path(name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("change\n", encoding="utf-8")
            with self.subTest(name=name):
                self.assertEqual(classify(removed, commit()), "native")
            path.unlink()
