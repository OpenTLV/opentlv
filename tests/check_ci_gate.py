"""Check the direct job results for the selected CI profile."""

import json
import os

# Each entry point selects one profile. The PR workflow uses the pr profile,
# and Full CI calls it with the full profile for a manual dispatch, the
# weekly schedule or a Release dispatch. Main checks the merged commit.
EVENTS = {
    "pull_request": "pr",
    "push": "main",
    "workflow_dispatch": "full",
    "schedule": "full",
}

NATIVE_JOBS = (
    "fixed-tlv",
    "linux-coverage",
    "linux-package",
    "macos-package",
    "linux-fuzz",
    "resource-usage",
    "callgrind",
    "windows-contracts",
    "first-party-analysis",
)

# The required conclusion of every direct dependency of each gate.
QUALIFICATION = dict.fromkeys((*NATIVE_JOBS, "classify", "workflow-analyzers"), "success")
PROFILES = {
    "pr": {**QUALIFICATION, "windows-package": "skipped", "native-consumers": "skipped"},
    "full": {**QUALIFICATION, "windows-package": "success", "native-consumers": "success"},
    "main": {"package": "success", "workflow-analyzers": "success"},
}


def check_results(event, needs, profile):
    expected_profile = EVENTS.get(event)
    if expected_profile is None:
        raise SystemExit(f"Unsupported CI event {event!r}")
    if profile != expected_profile:
        raise SystemExit(f"{event} requires the {expected_profile} profile, got {profile!r}")
    expected = PROFILES[profile]
    if not isinstance(needs, dict):
        raise SystemExit("JOB_RESULTS must be an object keyed by job ID")
    if needs.keys() != expected.keys():
        missing = sorted(expected.keys() - needs.keys())
        unexpected = sorted(needs.keys() - expected.keys())
        raise SystemExit(f"{profile} dependencies: missing {missing}, unexpected {unexpected}")

    if "classify" in expected:
        classifier = needs["classify"]
        outputs = classifier.get("outputs") if isinstance(classifier, dict) else None
        mode = outputs.get("mode") if isinstance(outputs, dict) else None
        if profile == "pr" and mode == "prose":
            expected = {**expected, **dict.fromkeys(NATIVE_JOBS, "skipped")}
        elif mode != "native":
            raise SystemExit(f"classify: invalid verification mode {mode!r} for {profile}")

    failures = []
    for job, required in expected.items():
        details = needs[job]
        actual = details.get("result") if isinstance(details, dict) else None
        if actual != required:
            failures.append(f"{job}: expected {required}, got {actual!r}")
    if failures:
        raise SystemExit("\n".join(failures))
    return [job for job, result in expected.items() if result == "skipped"]


if __name__ == "__main__":
    event = os.environ.get("GITHUB_EVENT_NAME", "")
    profile = os.environ.get("CI_PROFILE", "")
    try:
        needs = json.loads(os.environ.get("JOB_RESULTS", ""))
    except json.JSONDecodeError as error:
        raise SystemExit(f"Invalid JOB_RESULTS: {error}") from None
    for job in check_results(event, needs, profile):
        print(f"{job}: permitted skip")
    print(f"All required job results match the {profile} policy for {event}")
