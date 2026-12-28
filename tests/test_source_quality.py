"""Check that the source-quality command catches real diagnostics in C99 and C++17."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import check_source_quality as quality


ROOT = Path(__file__).resolve().parents[1]
RUNNER = Path("tests/check_source_quality.py")


class SourceQuality(unittest.TestCase):
    def test_tidy_group_coverage_after_rename_and_addition(self):
        original = Path("tests/old_test.cpp")
        renamed = Path("tests/renamed_test.cpp")
        added = Path("include/opentlv/new.h")
        cpp_tests = {Path(f"tests/{i}_test.cpp") for i in range(24)}
        with tempfile.TemporaryDirectory() as directory, patch.object(quality, "ROOT", Path(directory)):
            for path in cpp_tests | {original}:
                target = quality.ROOT / path
                target.parent.mkdir(exist_ok=True)
                target.touch()
            self.assertEqual(quality.source_files(), cpp_tests | {original})
            (quality.ROOT / original).rename(quality.ROOT / renamed)
            (quality.ROOT / added).parent.mkdir(parents=True)
            (quality.ROOT / added).touch()
            files = quality.source_files()
        self.assertEqual(files, cpp_tests | {renamed, added})
        with patch("builtins.print"), patch.object(quality, "tool_path", side_effect=lambda name: name), \
                patch.object(quality, "run_group", return_value=(0, 1, "")) as run:
            quality.run_checks(["format", "cppcheck", "tidy"], files, ["-Iprobe"])
        expected = {"c": {added}, "c++": files}
        for check in ("format", "cppcheck", "tidy"):
            for language, paths in ({"": files} if check == "format" else expected).items():
                groups = [args[3] for args, _ in run.call_args_list if args[:3] == (check, check, language)]
                self.assertCountEqual([path for group in groups for path in group], paths)
                for group in groups:
                    self.assertEqual(group, sorted(group))
                if (check, language) == ("tidy", "c++"):
                    self.assertGreater(len(groups), 1)
                    for group in groups:
                        self.assertTrue(any(path.name.endswith("_test.cpp") for path in group))

    def test_missing_group_fails_analysis(self):
        with patch.object(quality, "tool_path", return_value="unused"), \
                patch.object(quality, "partition", return_value=[]), \
                self.assertRaisesRegex(ValueError, "Incomplete"):
            quality.run_checks(["tidy"], {Path("tests/one.cpp")}, [])

    def test_parallel_failure_reports_both_languages(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for relative in (RUNNER, Path(".clang-format"), Path(".clang-tidy")):
                (root / relative).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / relative, root / relative)
            names = ("invalid_c.c", "invalid_cpp.cpp")
            for name in names:
                (root / "tests" / name).write_text(
                    "int probe(void)\n{\n    int *p = 0;\n    return *p;\n}\n", encoding="utf-8")
            result = subprocess.run([sys.executable, "-B", root / RUNNER], cwd=root,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            self.assertNotEqual(result.returncode, 0)
            blocks = result.stdout.split("FAILED ")[1:]
            for language, name, other in (("c", names[0], names[1]), ("c++", names[1], names[0])):
                matching = [block for block in blocks if block.startswith(f"tidy {language} 1/1:")]
                self.assertEqual(len(matching), 1, result.stdout)
                self.assertRegex(matching[0], rf"{name}:.*clang-analyzer-core.NullDereference")
                self.assertNotIn(other, matching[0])

    def test_clean_and_failing_sources(self):
        for name in ("src/probe.c", "tests/probe.cpp", "include/standalone.h"):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                for relative in (RUNNER, Path(".clang-format"), Path(".clang-tidy")):
                    (root / relative).parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(ROOT / relative, root / relative)
                probe = root / name
                probe.parent.mkdir(parents=True, exist_ok=True)
                # A build tree may contain generated sources and fetched dependencies.
                excluded = probe.parent / "_deps/example-src/broken.cpp"
                excluded.parent.mkdir(parents=True)
                excluded.write_text("#error out of scope\n", encoding="utf-8")

                def check(*args):
                    return subprocess.run([sys.executable, "-B", root / RUNNER, *args], cwd=root,
                                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          text=True, errors="replace")

                probe.write_text("int probe(void);\n", encoding="utf-8")
                clean = check()
                self.assertEqual(clean.returncode, 0, clean.stdout)
                probe.write_text("int      probe(    void );\n", encoding="utf-8")
                formatting = check("--check", "format")
                self.assertNotEqual(formatting.returncode, 0, formatting.stdout)
                self.assertIn("clang-format-violations", formatting.stdout)

                null = "0" if probe.suffix == ".c" else "nullptr"
                body = f"int probe(void)\n{{\n    int *p = {null};\n    return *p;\n}}\n"
                # The .h probe only fails when analyzed as a C++17 consumer would see it.
                mode = "__STDC_VERSION__ == 199901L" if probe.suffix == ".c" else "__cplusplus == 201703L"
                probe.write_text(f"#if {mode}\n{body}#endif\n", encoding="utf-8")
                for tool, diagnostic in (("tidy", "clang-analyzer-core.NullDereference"),
                                         ("cppcheck", "nullPointer")):
                    with self.subTest(tool=tool):
                        result = check("--check", tool)
                        self.assertNotEqual(result.returncode, 0, result.stdout)
                        self.assertIn(diagnostic, result.stdout)
                        self.assertIn(probe.name, result.stdout)


if __name__ == "__main__":
    unittest.main()
