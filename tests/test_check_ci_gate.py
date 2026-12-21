"""Regression checks for required GitHub Actions job results."""

import unittest

from check_ci_gate import check_results


def job_results(windows_package="success"):
    return {
        "fixed-tlv": {"result": "success"},
        "callgrind": {"result": "success"},
        "resource-usage": {"result": "success"},
        "windows-contracts": {"result": "success"},
        "first-party-analysis": {"result": "success"},
        "workflow-analyzers": {"result": "success"},
        "windows-package": {"result": windows_package},
    }


TRIGGERS = (
    ("pull_request", "standard", "skipped"),
    ("push", "standard", "skipped"),
    # Full CI calls the workflow from a manual or Release dispatch and the weekly schedule.
    ("workflow_dispatch", "full", "success"),
    ("schedule", "full", "success"),
)


class QualityGate(unittest.TestCase):
    def test_each_job_conclusion_on_each_trigger(self):
        for event, profile, windows_package in TRIGGERS:
            passing = job_results(windows_package)
            check_results(event, passing, profile)
            for job, details in passing.items():
                for result in ("success", "failure", "cancelled", "skipped"):
                    if result == details["result"]:
                        continue
                    with self.subTest(event=event, job=job, result=result):
                        with self.assertRaisesRegex(SystemExit, job):
                            check_results(event, {**passing, job: {"result": result}}, profile)

    def test_each_trigger_requires_its_profile(self):
        for event, profile, windows_package in TRIGGERS:
            other = "standard" if profile == "full" else "full"
            for selected in (other, "", None):
                with self.subTest(event=event, profile=selected):
                    with self.assertRaisesRegex(SystemExit, f"{event} requires the {profile} profile"):
                        check_results(event, job_results(windows_package), selected)

    def test_missing_and_unexpected_dependencies(self):
        for job in job_results():
            needs = job_results()
            del needs[job]
            with self.subTest(job=job), self.assertRaisesRegex(SystemExit, job):
                check_results("schedule", needs, "full")
        with self.assertRaisesRegex(SystemExit, "extra-job"):
            check_results("schedule", {**job_results(), "extra-job": {"result": "success"}}, "full")

    def test_unknown_event_or_malformed_results(self):
        with self.assertRaisesRegex(SystemExit, "release"):
            check_results("release", job_results(), "full")
        with self.assertRaisesRegex(SystemExit, "JOB_RESULTS"):
            check_results("schedule", [], "full")
        for details in ({}, None, {"result": "neutral"}):
            with self.subTest(details=details), self.assertRaisesRegex(SystemExit, "fixed-tlv"):
                check_results("schedule", {**job_results(), "fixed-tlv": details}, "full")
