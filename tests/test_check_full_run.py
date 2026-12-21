"""Regression checks for the Full CI job inventory and evidence."""

import json
from pathlib import Path
import unittest

from check_full_run import FULL_ARTIFACTS, FULL_JOBS, evaluate, summary

ROOT = Path(__file__).resolve().parents[1]
SHA = "0123456789abcdef0123456789abcdef01234567"
RUN_ID = 1001


def context(event="workflow_dispatch", release_version=""):
    return {
        "repository": "OpenTLV/opentlv",
        "sha": SHA,
        "ref": "refs/heads/main",
        "event": event,
        "run_id": RUN_ID,
        "run_attempt": 1,
        "release_version": release_version,
    }


def needs():
    return {"select": {"result": "success"}, "qualify": {"result": "success"}}


def jobs(prefix=""):
    listed = [
        {"name": f"{prefix}select", "status": "completed", "conclusion": "success", "head_sha": SHA},
        {"name": f"{prefix}full-quality", "status": "in_progress", "conclusion": None, "head_sha": SHA},
    ]
    for index, name in enumerate(FULL_JOBS):
        listed.append(
            {
                "id": index,
                "name": f"{prefix}qualify / {name}",
                "status": "completed",
                "conclusion": "success",
                "head_sha": SHA,
            }
        )
    return listed


def artifacts(run_id=RUN_ID):
    return [
        {
            "id": index,
            "name": name,
            "size_in_bytes": 100,
            "digest": f"sha256:{index:064x}",
            "expired": False,
            "workflow_run": {"id": run_id, "head_sha": SHA},
        }
        for index, name in enumerate(FULL_ARTIFACTS)
    ]


def run():
    return {"id": RUN_ID, "head_sha": SHA}


def with_job(listed, name, **changes):
    return [{**job, **changes} if job["name"].endswith(f"qualify / {name}") else job for job in listed]


class FullRun(unittest.TestCase):
    def assertFails(self, text, *args):
        failures, evidence = evaluate(*args)
        self.assertEqual(evidence["result"], "failure")
        self.assertIn(text, "\n".join(failures))

    def test_manual_weekly_and_release_runs_pass(self):
        for event, prefix, version in (
            ("workflow_dispatch", "", ""),
            ("schedule", "", ""),
            # Release calls full.yml, so GitHub prefixes its job names.
            ("workflow_dispatch", "full-ci / ", "0.3.0-rc.1"),
        ):
            with self.subTest(event=event, prefix=prefix):
                failures, evidence = evaluate(context(event, version), needs(), run(), jobs(prefix), artifacts())
                self.assertEqual(failures, [])
                self.assertEqual(evidence["result"], "success")
                self.assertEqual([job["name"] for job in evidence["jobs"]], list(FULL_JOBS))
                self.assertEqual([item["name"] for item in evidence["artifacts"]], list(FULL_ARTIFACTS))

    def test_each_job_must_succeed(self):
        for name in FULL_JOBS:
            for conclusion in ("failure", "cancelled", "skipped", "neutral"):
                with self.subTest(job=name, conclusion=conclusion):
                    listed = with_job(jobs(), name, conclusion=conclusion)
                    self.assertFails(f"{name}: expected success", context(), needs(), run(), listed, artifacts())
            with self.subTest(job=name, status="in_progress"):
                listed = with_job(jobs(), name, status="in_progress", conclusion=None)
                self.assertFails(f"{name}: expected success, got 'in_progress'", context(), needs(), run(), listed, artifacts())

    def test_failed_package_check(self):
        listed = with_job(jobs("full-ci / "), "windows-package (x64) / verify", conclusion="failure")
        self.assertFails("windows-package (x64) / verify: expected success, got 'failure'", context(), needs(), run(), listed, artifacts())

    def test_missing_matrix_leg_and_unexpected_jobs(self):
        for name in FULL_JOBS:
            with self.subTest(job=name):
                listed = [job for job in jobs() if not job["name"].endswith(f"qualify / {name}")]
                self.assertFails(f"missing Full job '{name}'", context(), needs(), run(), listed, artifacts())
        extra = jobs() + [{"name": "qualify / windows-package (arm64) / verify", "status": "completed", "conclusion": "success", "head_sha": SHA}]
        self.assertFails("unexpected Full job 'windows-package (arm64) / verify'", context(), needs(), run(), extra, artifacts())
        duplicate = jobs() + [jobs()[-1]]
        self.assertFails("duplicate Full job 'fixed-tlv-quality'", context(), needs(), run(), duplicate, artifacts())

    def test_jobs_artifacts_and_run_must_match_the_selected_commit(self):
        other = "f" * 40
        listed = with_job(jobs(), "callgrind", head_sha=other)
        self.assertFails(f"callgrind: ran on '{other}'", context(), needs(), run(), listed, artifacts())
        self.assertFails("reports", context(), needs(), {"id": RUN_ID, "head_sha": other}, jobs(), artifacts())
        self.assertFails("reports", context(), needs(), {"id": 7, "head_sha": SHA}, jobs(), artifacts())

    def test_each_artifact_comes_from_this_run(self):
        for index, name in enumerate(FULL_ARTIFACTS):
            with self.subTest(artifact=name):
                listed = [item for item in artifacts() if item["name"] != name]
                self.assertFails(f"missing Full artifact '{name}'", context(), needs(), run(), jobs(), listed)
        # A weekly or manual Full run on the same commit cannot supply release evidence.
        weekly = artifacts(run_id=999)
        self.assertFails("fixed-tlv-source: artifact 0 belongs to run 999", context(), needs(), run(), jobs(), weekly)
        expired = [{**item, "expired": item["name"] == "fixed-tlv-source"} for item in artifacts()]
        self.assertFails("fixed-tlv-source: artifact 0 expired", context(), needs(), run(), jobs(), expired)
        self.assertFails("fixed-tlv-source: artifact without a numeric ID", context(), needs(), run(), jobs(), [{**artifacts()[0], "id": None}] + artifacts()[1:])

    def test_rerun_selects_the_newest_artifact(self):
        # A re-run job uploads again and GitHub keeps the earlier attempt's artifact.
        rerun = {**artifacts()[0], "id": 500, "digest": "sha256:" + "b" * 64}
        for listed in (artifacts() + [rerun], [rerun] + artifacts()):
            with self.subTest(order=listed[0]["id"]):
                failures, evidence = evaluate(context(), needs(), run(), jobs(), listed)
                self.assertEqual(failures, [])
                source = evidence["artifacts"][0]
                self.assertEqual((source["name"], source["id"], source["superseded"]), ("fixed-tlv-source", 500, [0]))
                self.assertEqual(len(evidence["artifacts"]), len(FULL_ARTIFACTS))
                self.assertIn("| fixed-tlv-source | 500 | 100 | `sha256:" + "b" * 64 + "` | 0 |", summary(evidence))
        # Every copy must still come from this run, and the selected copy must be available.
        foreign = {**rerun, "id": 501, "workflow_run": {"id": 999, "head_sha": SHA}}
        self.assertFails("artifact 501 belongs to run 999", context(), needs(), run(), jobs(), artifacts() + [rerun, foreign])
        self.assertFails("fixed-tlv-source: artifact 500 expired", context(), needs(), run(), jobs(), artifacts() + [{**rerun, "expired": True}])
        failures, _ = evaluate(context(), needs(), run(), jobs(), [{**artifacts()[0], "expired": True}, rerun] + artifacts()[1:])
        self.assertEqual(failures, [])

    def test_full_dependencies_and_trigger(self):
        for job in needs():
            for result in ("failure", "cancelled", "skipped"):
                with self.subTest(job=job, result=result):
                    self.assertFails(f"{job}: expected success", context(), {**needs(), job: {"result": result}}, run(), jobs(), artifacts())
            missing = needs()
            del missing[job]
            with self.subTest(job=job, result="missing"):
                self.assertFails(job, context(), missing, run(), jobs(), artifacts())
        self.assertFails("extra", context(), {**needs(), "extra": {"result": "success"}}, run(), jobs(), artifacts())
        self.assertFails("JOB_RESULTS", context(), [], run(), jobs(), artifacts())
        for event in ("pull_request", "push"):
            with self.subTest(event=event):
                self.assertFails(f"Unsupported Full trigger '{event}'", context(event), needs(), run(), jobs(), artifacts())

    def test_inventory_selects_every_supported_preset(self):
        presets = json.loads((ROOT / "CMakePresets.json").read_text(encoding="utf-8"))
        supported = {preset["name"] for preset in presets["testPresets"] if not preset.get("hidden")}
        selected = [preset for names in FULL_JOBS.values() for preset in names]
        self.assertEqual(len(selected), len(set(selected)))
        self.assertEqual(set(selected), supported)

    def test_summary_identifies_the_run(self):
        _, evidence = evaluate(context("schedule"), needs(), run(), jobs(), artifacts())
        report = summary(evidence)
        for text in (SHA, "`schedule`", f"{RUN_ID} / 1", "| Profile | full |", "`windows-x86-shared`", "fixed-tlv-source", "sha256:"):
            self.assertIn(text, report)
