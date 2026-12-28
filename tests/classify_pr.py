"""Select native verification unless Git proves the entire PR changes only prose."""

import os
import re
import subprocess


PROSE_PATHS = {
    b"docs/architecture.md",
    b"docs/ci-workflow-audit.md",
    b"docs/error-handling.md",
    b"docs/governance.md",
    b"docs/testing.md",
}

# git diff --raw --no-renames emits one header and one literal path per change.
# Only non-executable regular files are eligible on either side of the change.
PROSE_MODES = {
    (b":000000", b"100644", b"A"),
    (b":100644", b"000000", b"D"),
    (b":100644", b"100644", b"M"),
}


def only_prose(changes):
    fields = changes.split(b"\0")
    if len(fields) < 3 or len(fields) % 2 != 1 or fields[-1] != b"":
        return False
    for header, path in zip(fields[0:-1:2], fields[1:-1:2]):
        parts = header.split(b" ")
        if len(parts) != 5 or path not in PROSE_PATHS:
            return False
        old_mode, new_mode, old_id, new_id, status = parts
        if (old_mode, new_mode, status) not in PROSE_MODES:
            return False
        if not all(re.fullmatch(b"[0-9a-f]{40}", oid) for oid in (old_id, new_id)):
            return False
    return True


def classify(base, head):
    if not all(re.fullmatch(r"[0-9a-f]{40}", sha) for sha in (base, head)):
        return "native"
    # Compare immutable event commits from their common ancestor. With rename
    # detection off, the deletion and addition must independently qualify.
    try:
        changes = subprocess.check_output([
            "git", "diff", "--merge-base", "--raw", "--no-abbrev", "-z",
            "--no-renames", "--no-ext-diff", "--ignore-submodules=none", base, head, "--",
        ])
    except subprocess.CalledProcessError:
        print("PR comparison unavailable. Selecting native verification.")
        return "native"
    return "prose" if only_prose(changes) else "native"


if __name__ == "__main__":
    mode = "native"
    if os.environ["GITHUB_EVENT_NAME"] == "pull_request":
        mode = classify(os.environ.get("BASE_SHA", ""), os.environ.get("HEAD_SHA", ""))
    print(f"Selected {mode} verification.")
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        print(f"mode={mode}", file=output)
