"""Check the direct job results for the selected Fixed TLV profile."""

import json
import os

# PR and push run the standard profile. Full CI calls the workflow for a
# manual dispatch, the weekly schedule or a Release dispatch and selects
# the full profile explicitly.
PROFILES = {
    "pull_request": "standard",
    "push": "standard",
    "workflow_dispatch": "full",
    "schedule": "full",
}


def check_results(event, needs, profile):
    expected_profile = PROFILES.get(event)
    if expected_profile is None:
        raise SystemExit(f"Unsupported CI event {event!r}")
    if profile != expected_profile:
        raise SystemExit(f"{event} requires the {expected_profile} profile, got {profile!r}")
    windows_package = "success" if profile == "full" else "skipped"

    expected = dict.fromkeys(
        (
            "fixed-tlv",
            "resource-usage",
            "callgrind",
            "windows-contracts",
            "first-party-analysis",
            "workflow-analyzers",
        ),
        "success",
    )
    expected["windows-package"] = windows_package
    if not isinstance(needs, dict):
        raise SystemExit("JOB_RESULTS must be an object keyed by job ID")
    if needs.keys() != expected.keys():
        missing = sorted(expected.keys() - needs.keys())
        unexpected = sorted(needs.keys() - expected.keys())
        raise SystemExit(f"{profile} dependencies: missing {missing}, unexpected {unexpected}")

    failures = []
    for job, required in expected.items():
        details = needs[job]
        actual = details.get("result") if isinstance(details, dict) else None
        if actual != required:
            failures.append(f"{job}: expected {required}, got {actual!r}")
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    event = os.environ.get("GITHUB_EVENT_NAME", "")
    profile = os.environ.get("CI_PROFILE", "")
    try:
        needs = json.loads(os.environ.get("JOB_RESULTS", ""))
    except json.JSONDecodeError as error:
        raise SystemExit(f"Invalid JOB_RESULTS: {error}") from None
    check_results(event, needs, profile)
    print(f"All required job results match the {profile} policy for {event}")
