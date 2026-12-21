"""Check the job legs and artifacts of one Full CI run attempt and record its evidence."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import time

# The Full call job in full.yml. GitHub prefixes reusable workflow job names
# with their caller, such as "full-ci / qualify / fixed-tlv" from Release.
CALL_JOB = "qualify"

# Every job leg in the full profile and the CMake test presets it runs.
FULL_JOBS = {
    "fixed-tlv": (
        "linux-gcc-debug",
        "linux-gcc-release",
        "linux-clang-release",
        "linux-clang-sanitizers",
        "linux-static",
        "linux-shared",
    ),
    "resource-usage (static)": (),
    "resource-usage (shared)": (),
    "callgrind": (),
    "windows-x86 / verify": ("windows-x86-release",),
    "windows-x64 / verify": ("windows-x64-debug",),
    "windows-package (x86) / verify": ("windows-x86-static", "windows-x86-shared"),
    "windows-package (x64) / verify": ("windows-x64-static", "windows-x64-shared"),
    "first-party-analysis": (),
    "workflow-analyzers": (),
    "fixed-tlv-quality": (),
}

FULL_ARTIFACTS = (
    "fixed-tlv-source",
    "ctest-reports",
    "ctest-reports-x86",
    "ctest-reports-x64",
    "coverage-reports",
    "fixed-tlv-memcheck",
    "fixed-tlv-resource-usage-static",
    "fixed-tlv-resource-usage-shared",
    "callgrind-instruction-counts",
    "fixed-tlv-performance",
)

TRIGGERS = ("workflow_dispatch", "schedule")


def relative_name(name):
    parts = name.split(" / ")
    if CALL_JOB not in parts:
        return None
    return " / ".join(parts[parts.index(CALL_JOB) + 1 :])


def check_needs(needs):
    if not isinstance(needs, dict):
        return ["JOB_RESULTS must be an object keyed by job ID"]
    expected = {"select", CALL_JOB}
    if needs.keys() != expected:
        missing = sorted(expected - needs.keys())
        unexpected = sorted(needs.keys() - expected)
        return [f"Full dependencies: missing {missing}, unexpected {unexpected}"]
    failures = []
    for job in sorted(expected):
        details = needs[job]
        actual = details.get("result") if isinstance(details, dict) else None
        if actual != "success":
            failures.append(f"{job}: expected success, got {actual!r}")
    return failures


def check_jobs(jobs, sha):
    failures = []
    found = {}
    for job in jobs:
        name = relative_name(job.get("name", ""))
        if name is None:
            continue
        if name not in FULL_JOBS:
            failures.append(f"unexpected Full job {name!r}")
        elif name in found:
            failures.append(f"duplicate Full job {name!r}")
        else:
            found[name] = job
    for name in FULL_JOBS:
        job = found.get(name)
        if job is None:
            failures.append(f"missing Full job {name!r}")
            continue
        conclusion = job.get("conclusion") if job.get("status") == "completed" else job.get("status")
        if conclusion != "success":
            failures.append(f"{name}: expected success, got {conclusion!r}")
        if job.get("head_sha") != sha:
            failures.append(f"{name}: ran on {job.get('head_sha')!r}, expected {sha}")
    return failures, found


def check_artifacts(artifacts, run_id, sha):
    failures = []
    found = {}
    for artifact in artifacts:
        name = artifact.get("name")
        if name not in FULL_ARTIFACTS:
            continue
        found.setdefault(name, []).append(artifact)
    for name in FULL_ARTIFACTS:
        candidates = found.get(name, [])
        if not candidates:
            failures.append(f"missing Full artifact {name!r}")
            continue
        for artifact in candidates:
            source = artifact.get("workflow_run") or {}
            if artifact.get("expired"):
                failures.append(f"{name}: artifact {artifact.get('id')} expired")
            if source.get("id") != run_id or source.get("head_sha") != sha:
                failures.append(
                    f"{name}: artifact {artifact.get('id')} belongs to run {source.get('id')!r} "
                    f"at {source.get('head_sha')!r}, expected run {run_id} at {sha}"
                )
    return failures, found


def evaluate(context, needs, run, jobs, artifacts):
    sha = context["sha"]
    failures = []
    if context["event"] not in TRIGGERS:
        failures.append(f"Unsupported Full trigger {context['event']!r}")
    if run.get("id") != context["run_id"] or run.get("head_sha") != sha:
        failures.append(f"run {run.get('id')!r} reports {run.get('head_sha')!r}, expected {sha}")
    failures += check_needs(needs)
    job_failures, found_jobs = check_jobs(jobs, sha)
    artifact_failures, found_artifacts = check_artifacts(artifacts, context["run_id"], sha)
    failures += job_failures + artifact_failures
    evidence = {
        **context,
        "profile": "full",
        "result": "failure" if failures else "success",
        "jobs": [
            {
                "name": name,
                "presets": list(FULL_JOBS[name]),
                "conclusion": found_jobs[name].get("conclusion") if name in found_jobs else None,
                "id": found_jobs[name].get("id") if name in found_jobs else None,
                "url": found_jobs[name].get("html_url") if name in found_jobs else None,
            }
            for name in FULL_JOBS
        ],
        "artifacts": [
            {
                "name": name,
                "id": artifact.get("id"),
                "size_in_bytes": artifact.get("size_in_bytes"),
                "digest": artifact.get("digest"),
            }
            for name in FULL_ARTIFACTS
            for artifact in found_artifacts.get(name, [])
        ],
        "failures": failures,
    }
    return failures, evidence


def summary(evidence):
    version = evidence["release_version"] or "CMake project version"
    lines = [
        "### Full CI evidence",
        "",
        "| Field | Value |",
        "| --- | --- |",
        f"| Result | {evidence['result']} |",
        f"| Commit | `{evidence['sha']}` |",
        f"| Trigger | `{evidence['event']}` on `{evidence['ref']}` |",
        f"| Run / attempt | {evidence['run_id']} / {evidence['run_attempt']} |",
        f"| Profile | {evidence['profile']} |",
        f"| Archive version | {version} |",
        "",
        "| Job | CMake presets | Conclusion |",
        "| --- | --- | --- |",
    ]
    for job in evidence["jobs"]:
        presets = ", ".join(f"`{preset}`" for preset in job["presets"]) or "-"
        lines.append(f"| {job['name']} | {presets} | {job['conclusion'] or 'missing'} |")
    lines += ["", "| Artifact | ID | Bytes | Digest |", "| --- | --- | ---: | --- |"]
    for artifact in evidence["artifacts"]:
        lines.append(
            f"| {artifact['name']} | {artifact['id']} | {artifact['size_in_bytes']} | `{artifact['digest']}` |"
        )
    if evidence["failures"]:
        lines += ["", "Failures:", ""] + [f"- {failure}" for failure in evidence["failures"]]
    return "\n".join(lines) + "\n"


def api(path, key=None):
    command = ["gh", "api", "--method", "GET"]
    if key is not None:
        command += ["--paginate", "--jq", f".{key}[]"]
    output = subprocess.run([*command, path], check=True, capture_output=True, text=True).stdout
    if key is None:
        return json.loads(output)
    return [json.loads(line) for line in output.splitlines() if line.strip()]


def fetch(context):
    repo, run_id, attempt = context["repository"], context["run_id"], context["run_attempt"]
    run = api(f"repos/{repo}/actions/runs/{run_id}")
    # Completed job conclusions can reach the API shortly after the gate starts.
    for delay in (0, 5, 10, 20):
        time.sleep(delay)
        jobs = api(f"repos/{repo}/actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100", "jobs")
        pending = [job for job in jobs if relative_name(job.get("name", "")) and job.get("status") != "completed"]
        if not pending:
            break
    artifacts = api(f"repos/{repo}/actions/runs/{run_id}/artifacts?per_page=100", "artifacts")
    return run, jobs, artifacts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("evidence", type=Path, help="JSON evidence file to write")
    args = parser.parse_args()
    context = {
        "repository": os.environ["GITHUB_REPOSITORY"],
        "sha": os.environ["GITHUB_SHA"],
        "ref": os.environ["GITHUB_REF"],
        "event": os.environ["GITHUB_EVENT_NAME"],
        "run_id": int(os.environ["GITHUB_RUN_ID"]),
        "run_attempt": int(os.environ["GITHUB_RUN_ATTEMPT"]),
        "release_version": os.environ.get("RELEASE_VERSION", ""),
    }
    try:
        needs = json.loads(os.environ.get("JOB_RESULTS", ""))
    except json.JSONDecodeError as error:
        raise SystemExit(f"Invalid JOB_RESULTS: {error}") from None
    failures, evidence = evaluate(context, needs, *fetch(context))
    args.evidence.parent.mkdir(parents=True, exist_ok=True)
    args.evidence.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    report = summary(evidence)
    summary_path = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary_path:
        with open(summary_path, "a", encoding="utf-8") as stream:
            stream.write(report)
    print(report)
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
