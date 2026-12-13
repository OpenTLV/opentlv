"""Negative controls for release contract and package inventories."""

import json
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest.mock import patch

from check_cmake_package import check_registered_tests
from run_ctest import passing_cases, required_cases


class ReleaseContracts(unittest.TestCase):
    def test_missing_and_skipped_allocator_case_fail(self):
        allocator = "DocumentModel.MatchesRandomEditsWithAnAllocationFailureAtEveryRequest"
        cases = required_cases("x64")
        self.assertIn(allocator, cases)
        junit = ET.Element("testsuite")
        for name in sorted(cases - {allocator}):
            ET.SubElement(junit, "testcase", name=name, status="run")
        with self.assertRaisesRegex(SystemExit, allocator):
            passing_cases(junit, "x64")
        case = ET.SubElement(junit, "testcase", name=allocator, status="run")
        ET.SubElement(case, "skipped")
        with self.assertRaisesRegex(SystemExit, allocator):
            passing_cases(junit, "x64")


class PackageTests(unittest.TestCase):
    def test_production_and_consumer_inventories(self):
        consumer = {"name": "document-consumer", "properties": []}
        for inventory, expected, message in (
            ([], {"document-consumer"}, "missing tests"),
            ([consumer], set(), "unexpected tests"),
            ([dict(consumer, properties=[{"name": "DISABLED", "value": True}])],
             {"document-consumer"}, "disabled or skippable"),
            ([dict(consumer, properties=[{"name": "SKIP_RETURN_CODE", "value": 0}])],
             {"document-consumer"}, "disabled or skippable"),
        ):
            with self.subTest(message=message), patch("check_cmake_package.subprocess.check_output",
                    return_value=json.dumps({"tests": inventory})):
                with self.assertRaisesRegex(SystemExit, message):
                    check_registered_tests(Path("build"), expected)
