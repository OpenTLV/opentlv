"""Regression checks for the macOS binary and relocation evidence."""

from pathlib import Path
import unittest
from unittest.mock import patch

from check_macos_native import check_archive, check_dylib, check_macho, loaded_modules


class MacOSInspection(unittest.TestCase):
    def setUp(self):
        self.path = Path("libopentlv_io.dylib")
        self.name = "@rpath/" + self.path.name
        self.commands = ("Load command 3\n      cmd LC_BUILD_VERSION\n  cmdsize 32\n"
                         " platform MACOS\n    minos 11.0\n      sdk 15.5\n"
                         "Load command 4\n      cmd LC_RPATH\n  cmdsize 32\n"
                         "     path @loader_path (offset 12)\n")
        self.output = {
            "-archs": "arm64\n",
            "-hv": "MH_MAGIC_64 ARM64 ALL 0x00 DYLIB 10 1000 NOUNDEFS\n",
            "-l": self.commands,
            "-D": f"{self.path}:\n{self.name}\n",
            "-L": (f"{self.path}:\n\t{self.name} (compatibility version 0.0.0)\n"
                   "\t@rpath/libopentlv_core.dylib (compatibility version 0.0.0)\n"
                   "\t/usr/lib/libSystem.B.dylib (compatibility version 1.0.0)\n"),
        }
        mock = patch("check_macos_native.apple", side_effect=lambda tool, flag, path: self.output[flag])
        mock.start()
        self.addCleanup(mock.stop)

    def test_archive_inspects_each_object_and_skips_the_ranlib_index(self):
        self.output["-t"] = "__.SYMDEF SORTED\none.o\ntwo.o\n"
        with patch("check_macos_native.subprocess.run"), patch("check_macos_native.check_macho") as check:
            check_archive(Path("lib.a"), "15.5")
        self.assertEqual([(call.args[0].name, *call.args[1:]) for call in check.call_args_list],
                         [("one.o", "OBJECT", "15.5"), ("two.o", "OBJECT", "15.5")])

    def test_require_thin_arm64_macos_and_exact_floor(self):
        check_macho(self.path, "DYLIB", "15.5")
        for flag, old, new in (("-archs", "arm64", "arm64 x86_64"), ("-hv", "ARM64", "X86_64"),
                               ("-l", "MACOS", "IOS"), ("-l", "11.0", "12.0"), ("-l", "15.5", "15.6")):
            with self.subTest(new=new), patch.dict(self.output, {flag: self.output[flag].replace(old, new)}):
                with self.assertRaises(ValueError):
                    check_macho(self.path, "DYLIB", "15.5")

    def test_numeric_platform_and_sdk_before_deployment_target(self):
        self.output["-l"] = self.commands.replace("MACOS", "1").replace(
            "minos 11.0\n      sdk 15.5", "sdk 15.5\n    minos 11.0")
        check_macho(self.path, "DYLIB", "15.5")

    def test_require_relocatable_install_names_and_search_paths(self):
        names = {self.name, "@rpath/libopentlv_core.dylib"}
        check_dylib(self.path, names, "15.5")
        for flag, old in (("-D", "@rpath"), ("-L", "@rpath/libopentlv_core"), ("-l", "@loader_path")):
            with self.subTest(flag=flag), patch.dict(self.output, {flag: self.output[flag].replace(old, "/build")}):
                with self.assertRaises(ValueError):
                    check_dylib(self.path, names, "15.5")

    def test_trace_preserves_spaces_and_requires_loader_evidence(self):
        path = "/moved prefix/lib/libopentlv_io.dylib"
        trace = "dyld[31]: <ABC> /usr/lib/libSystem.B.dylib\n"
        self.assertEqual(loaded_modules(trace), set())
        self.assertEqual(loaded_modules(trace + f"dyld[31]: <DEF> {path}\n"), {Path(path).resolve()})
        with self.assertRaises(ValueError):
            loaded_modules("")
