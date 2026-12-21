"""Run all CTest cases, save their results and verify required suite coverage."""

import argparse
import json
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

from release_baseline import BASELINE, INVENTORY


def required_cases(architecture):
    cases = json.loads((BASELINE / "ctest-cases.json").read_text(encoding="utf-8"))
    required = set(cases["common"])
    required.update(
        f"WireLayouts/{case}/{order}{width}"
        for case in cases["wire_layouts"]
        for order in ("BigEndian", "LittleEndian")
        for width in range(1, 9)
    )
    if architecture:
        required.update(cases[architecture])
    required.update((INVENTORY / "ctest-cases.txt").read_text(encoding="utf-8").splitlines())
    return required


def passing_cases(junit, architecture):
    passed = {case.attrib["name"] for case in junit.iter("testcase")
              if case.get("status") == "run"
              and all(case.find(tag) is None for tag in ("skipped", "failure", "error"))}
    required = required_cases(architecture)
    missing = required - passed
    if missing:
        raise SystemExit("Missing passing release cases: " + ", ".join(sorted(missing)))
    print(f"Verified {len(required)} required release cases ({architecture or 'common'} profile)")
    return passed


def run(build, config, reports, architecture=None, preset=None):
    reports.mkdir(parents=True, exist_ok=True)
    summary = reports / "passed-cases.txt"
    summary.unlink(missing_ok=True)
    toolchain = (build / "tests" / "toolchain.txt").read_text(encoding="utf-8")
    toolchain += f"Configuration: {config}\n"
    (reports / "toolchain.txt").write_text(toolchain, encoding="utf-8")
    print(toolchain, end="", flush=True)
    junit = reports / "junit.xml"
    ctest = ["ctest", "--preset", preset] if preset else ["ctest", "--test-dir", build, "-C", config]
    subprocess.run([*ctest, "--output-on-failure", "--no-tests=error",
                    "--output-junit", junit, "--output-log", reports / "ctest.log"],
                   check=True)

    passed = passing_cases(ET.parse(junit), architecture)
    inventory = json.loads(subprocess.check_output([*ctest, "--show-only=json-v1"], text=True))["tests"]
    print(f"{config}: {len(passed)}/{len(inventory)} discovered CTest cases passed")
    labels = set()
    for test in inventory:
        if test["name"] in passed:
            for prop in test["properties"]:
                if prop["name"] == "LABELS":
                    labels.update(prop["value"])
    missing = {"core", "io", "document", "integration"} - labels
    if missing:
        raise SystemExit("No passing CTest case for required suite(s): " + ", ".join(sorted(missing)))
    summary.write_bytes(("\n".join(sorted(passed)) + "\n").encode("utf-8"))
    return passed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("config", choices=("Debug", "Release"))
    parser.add_argument("reports", type=Path)
    parser.add_argument("--preset", help="run the repository test preset for this build and configuration")
    profiles = parser.add_mutually_exclusive_group()
    for architecture in ("x86", "x64"):
        profiles.add_argument(f"--require-{architecture}", dest="architecture", action="store_const",
                              const=architecture, help=f"require passing {architecture} ABI and native-size cases")
    args = parser.parse_args()
    run(args.build.resolve(), args.config, args.reports.resolve(), args.architecture, args.preset)
