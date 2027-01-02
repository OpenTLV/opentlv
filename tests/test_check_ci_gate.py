"""Regression checks for required GitHub Actions job results."""

import unittest

from check_ci_gate import check_results


def qualification_results(windows_package):
    return {
        "classify": {"result": "success", "outputs": {"mode": "native"}},
        "fixed-tlv": {"result": "success"},
        "linux-coverage": {"result": "success"},
        "macos-package": {"result": "success"},
        "linux-package": {"result": "success"},
        "linux-fuzz": {"result": "success"},
        "callgrind": {"result": "success"},
        "resource-usage": {"result": "success"},
        "windows-contracts": {"result": "success"},
        "first-party-analysis": {"result": "success"},
        "workflow-analyzers": {"result": "success"},
        "windows-package": {"result": windows_package},
        "native-consumers": {"result": windows_package},
    }


def job_results(profile):
    if profile == "main":
        return {"package": {"result": "success"}, "workflow-analyzers": {"result": "success"}}
    return qualification_results("success" if profile == "full" else "skipped")


TRIGGERS = (
    ("pull_request", "pr"),
    ("push", "main"),
    # Full CI calls the PR workflow from a manual or Release dispatch and the weekly schedule.
    ("workflow_dispatch", "full"),
    ("schedule", "full"),
)
PROFILES = ("pr", "main", "full")


class QualityGate(unittest.TestCase):
    def test_each_job_conclusion_on_each_trigger(self):
        for event, profile in TRIGGERS:
            passing = job_results(profile)
            check_results(event, passing, profile)
            for job, details in passing.items():
                for result in ("success", "failure", "cancelled", "skipped"):
                    if result == details["result"]:
                        continue
                    with self.subTest(event=event, job=job, result=result):
                        with self.assertRaisesRegex(SystemExit, job):
                            check_results(event, {**passing, job: {**details, "result": result}}, profile)

    def test_exact_prose_pr_results(self):
        needs = job_results("pr")
        needs["classify"]["outputs"]["mode"] = "prose"
        for job in needs:
            if job not in ("classify", "workflow-analyzers"):
                needs[job]["result"] = "skipped"
        check_results("pull_request", needs, "pr")
        for job, details in needs.items():
            for result in {"success", "skipped", "failure", "cancelled"} - {details["result"]}:
                with self.subTest(job=job, result=result), self.assertRaisesRegex(SystemExit, job):
                    check_results("pull_request", {**needs, job: {**details, "result": result}}, "pr")

    def test_classifier_must_report_an_explicit_mode_and_full_requires_native(self):
        for event, profile in TRIGGERS:
            if profile == "main":
                continue
            needs = job_results(profile)
            for outputs in (None, {}, {"mode": ""}, {"mode": "unknown"}):
                needs["classify"]["outputs"] = outputs
                with self.subTest(profile=profile, outputs=outputs), self.assertRaisesRegex(SystemExit, "classify"):
                    check_results(event, needs, profile)
            if profile == "full":
                needs["classify"]["outputs"] = {"mode": "prose"}
                with self.assertRaisesRegex(SystemExit, "classify"):
                    check_results(event, needs, profile)

    def test_each_trigger_requires_its_profile(self):
        for event, profile in TRIGGERS:
            others = [other for other in PROFILES if other != profile]
            for selected in (*others, "standard", "", None):
                with self.subTest(event=event, profile=selected):
                    with self.assertRaisesRegex(SystemExit, f"{event} requires the {profile} profile"):
                        check_results(event, job_results(profile), selected)

    def test_missing_and_unexpected_dependencies(self):
        for event, profile in TRIGGERS:
            for job in job_results(profile):
                needs = job_results(profile)
                del needs[job]
                with self.subTest(event=event, job=job), self.assertRaisesRegex(SystemExit, job):
                    check_results(event, needs, profile)
            with self.subTest(event=event), self.assertRaisesRegex(SystemExit, "extra-job"):
                check_results(event, {**job_results(profile), "extra-job": {"result": "success"}}, profile)

    def test_main_rejects_the_qualification_inventory(self):
        for windows_package in ("success", "skipped"):
            with self.subTest(windows_package=windows_package):
                with self.assertRaisesRegex(SystemExit, "main dependencies: missing \\['package'\\]"):
                    check_results("push", qualification_results(windows_package), "main")
        with self.assertRaisesRegex(SystemExit, "pr dependencies: missing .*unexpected \\['package'\\]"):
            check_results("pull_request", job_results("main"), "pr")

    def test_unknown_event_or_malformed_results(self):
        for event in ("release", "pull_request_target", "merge_group"):
            with self.subTest(event=event), self.assertRaisesRegex(SystemExit, event):
                check_results(event, job_results("full"), "full")
        for event, profile in TRIGGERS:
            with self.subTest(event=event), self.assertRaisesRegex(SystemExit, "JOB_RESULTS"):
                check_results(event, [], profile)
            job = next(iter(job_results(profile)))
            for details in ({}, None, {"result": "neutral"}):
                with self.subTest(event=event, details=details), self.assertRaisesRegex(SystemExit, job):
                    check_results(event, {**job_results(profile), job: details}, profile)
