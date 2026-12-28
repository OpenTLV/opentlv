# Repository governance

## Community defaults

OpenTLV/opentlv inherits the organization's contribution, conduct, security,
and support policies, all five issue forms, and the pull request template.
There are no local overrides. Keep the project license and any applicable
notices in this repository. See the [adoption guide] for how GitHub resolves
shared files.

On 2026-11-23, [Community Standards] linked the shared contribution, conduct,
security, and pull request files. The [security policy] displayed private
reporting instructions, and the chooser's [community support destination]
was reachable. On 2026-11-17, the maintainer saw all five forms and both
contact links in the chooser and accepted the shared PR template. Prefilling
the description of a new PR still needs direct observation. [Adoption record]

| Issue form | Default in this repository |
| --- | --- |
| Bug report | `bug` label |
| Feature request | `enhancement` label |
| Task | `Task` organization issue type |
| Chore | `chore` label |
| Epic | `Epic` organization issue type |

All three [repository labels] were present on 2026-11-23. The maintainer
confirmed both organization issue types and saw the expected defaults
preselected in the inherited forms on 2026-11-18. Automatic assignment on
submission and the chooser as seen by a signed-in non-maintainer remain
untested. [Form verification] · [Adoption record]

## Merging to main

Use a pull request with signed commits and resolve review conversations before
merging. Use a regular merge commit to preserve the branch history. The
[effective rules for main] and the [repository ruleset] showed the following
on 2026-11-23.

- The active ruleset targets only `refs/heads/main`. It requires signatures
  and a pull request, permits only merge commits, and blocks force pushes
  and branch deletion.
- The solo-maintainer configuration requires zero approving reviews and
  requires conversation resolution. Code Owner approval, last-push approval,
  and linear history are disabled.
- The [maintainer audit] recorded an empty bypass list. The public ruleset
  response on 2026-11-23 did not expose that list.

The [effective rules for main] require an up-to-date branch and the
`fixed-tlv-quality` status from GitHub Actions (app ID `15368`). The
[v0.3.0 CI audit](ci-workflow-audit.md) records the observed check on PR #217,
the worker and artifact inventory, and timing budgets by entry point.
A repository admin can verify or restore the check under the
[governance baseline] as follows.

1. Let **PR** finish on a pull request containing the gate. Verify
   the exact check-run name `fixed-tlv-quality`, conclusion `success` and
   source **GitHub Actions** (app ID `15368`) on that PR.
2. In **Settings → Rules → Rulesets → main-protection → Edit**, enable
   **Require status checks to pass**. Add `fixed-tlv-quality` with
   **GitHub Actions** as the expected source. Enable **Require branches to
   be up to date before merging** and save the active ruleset. This single
   context covers the worker jobs listed below.
3. Inspect the [effective rules for main]. The `required_status_checks`
   rule must show `strict_required_status_checks_policy: true` and a check
   with `context: fixed-tlv-quality` and `integration_id: 15368`. Verify on
   a PR without bypass that the merge is blocked while the gate is pending
   or failing and that a successful gate satisfies the check on the current
   revision. Verify the signatures on the merge commit and introduced commits.

## Continuous integration

Four entry points share the job definitions. The [PR workflow] tests the
proposed merge of each pull request into `main` and reports the required
`fixed-tlv-quality` check. The [Main workflow] checks the exact commit of
each push to `main`. Because the ruleset requires an up-to-date branch,
that merge commit has the tree the PR tested. The [Full workflow] is the
only entry point for Full CI. It runs on manual dispatch for the selected
ref, every Monday at 06:43 UTC on the default branch, and once in each
[Release](#release-automation) dispatch. Full calls the PR jobs at its own
commit with the `full` input set, so every Full run selects the same checks
whatever its trigger. A newer update to a PR cancels that PR's earlier run,
and a newer push to `main` cancels the earlier Main run. Full and Release
runs use other concurrency groups, so these cancellations never stop them.

On a PR, `classify` compares the event's base and head commits from their
merge base using a full Git checkout. Only changes to ordinary,
non-executable files at these five paths qualify as prose:

- `docs/architecture.md`
- `docs/ci-workflow-audit.md`
- `docs/error-handling.md`
- `docs/governance.md`
- `docs/testing.md`

Git reports renames as a deletion and an addition. Both paths must qualify.
An empty, unavailable or malformed diff selects native verification. So does
any other path, including a new Markdown guide. Before expanding the list,
check how tests, builds, packages, examples and releases consume the file.
For example, coverage reads the API mapping in `docs/coverage.md`, package
tests extract examples from the README and C++ guide, header checks compile
examples from several guides, and Release reads `CHANGELOG.md`.

The table gives the native PR inventory. For a prose PR, only `classify`,
`workflow-analyzers` and the aggregate run. The analyzers check Markdown
links and heading targets on every proposed merge, including links from
other documents to a renamed or deleted page.

| Job and scope | Native PR to `main` | Push to `main` | Manual Full | Weekly and Release Full |
| --- | --- | --- | --- | --- |
| `classify` · verification mode | Compare PR commits | Skip | Select native | Select native |
| `fixed-tlv` · GCC 13 and Clang 18 x64 Debug/Release contracts, Clang ASan/UBSan, GCC Debug Memcheck, public headers | GCC headers | Skip | GCC + Clang headers | GCC + Clang headers |
| `linux-coverage` · two matching production coverage reports | Run | Skip | Run | Run |
| `linux-fuzz` · seed replay and bounded mutation | Run | Skip | Run | Run |
| `windows-contracts` · MSVC Win32 Release and x64 Debug contracts, ABI and native-size boundaries | Run both | Skip | Run both | Run both |
| `resource-usage` · allocation probes and two clean footprint builds for each of static and shared linkage | Run both | Skip | Run both | Run both |
| `callgrind` · compare the candidate with the reviewed baseline for instruction counts and binary size, publish timing observations | Run | Skip | Run | Run |
| `windows-package` · MSVC Win32 and x64 static/shared symbols and C99 and C++17 consumers of the build tree, original install prefix and relocated prefix | Skip | Skip | Run both | Run both |
| `first-party-analysis` · clang-format, clang-tidy, Cppcheck and deliberate C99/C++17 violation checks | Run | Skip | Run | Run |
| `linux-package` (PR and Full), `package` (Main) · source archive of the selected commit, Linux GCC 13 static and shared libraries built, installed, relocated and used by C99 and C++17 consumers, symbols | Run | Run | Run and retain archive | Run and retain archive |
| `workflow-analyzers` · gate regression tests, signed release rehearsal, actionlint, zizmor | Offline audit | Online audit | Offline audit | Online audit |
| Aggregate result | `fixed-tlv-quality` | `main-quality` | `fixed-tlv-quality`, `full-quality` | `fixed-tlv-quality`, `full-quality` |

Main omits the workers that would repeat PR coverage of the same tree. It
exercises the merged library as a downstream consumer and audits the
workflows with GitHub API data. GitHub's managed CodeQL setup analyzes PRs
and pushes to `main` independently of these workflows and keeps its own
results. A failing Main run takes priority over further feature work. Fix
or revert the cause before merging other changes.

The performance and resource jobs run before merge so reviewers can inspect
regressions and proposed baseline updates. The Linux package check builds
the [source archive](release-artifacts.md) twice and tests static and shared
packages from the extracted files. Full CI retains the verified archive and
adds the second header compiler and Windows package checks. If one
resource or Windows contract matrix leg fails, its sibling can finish and publish its report.
Actions use full commit pins and read-only repository access. Checkout
disables credential persistence.

`fixed-tlv-quality` directly depends on the classifier and all ten worker IDs. Its
`always()` condition lets it inspect [GitHub's job results] after a worker
fails or skips. The gate requires `success` from every selected worker,
including all matrix legs. On a native PR it requires `windows-package`
to skip. On a prose PR it also requires all eight native workers to skip.
The gate logs each permitted skip. An invalid classifier output, a failed
classifier or any unexpected job result fails the gate.
The gate also requires the `pr` profile on a PR and
the `full` profile when Full calls the workflow. `main-quality` applies the
same rules to `package` and `workflow-analyzers` with the `main` profile.
Only the PR workflow defines `fixed-tlv-quality` as a top-level job, so
each PR revision has one check with that name. Full reports the same gate
as `qualify / fixed-tlv-quality`, and Main reports `main-quality`. Keep
each workflow's `needs` list and [gate policy](../tests/check_ci_gate.py)
in sync when adding jobs.

The Full workflow adds its own always-running `full-quality` gate after
the `select` job and the PR call. It reads the jobs of the current
run attempt and the run's artifacts from the GitHub API. It requires each
of the fifteen Full job legs, including every matrix leg and the inner
`fixed-tlv-quality` gate, to succeed on the run's commit. It also requires
every Full artifact from this run. A failed, cancelled, skipped, missing,
duplicate or unexpected leg fails the gate, as does an artifact from
another run. A re-run job uploads its artifacts again and GitHub keeps
the earlier copy under the same name. The gate selects the newest
artifact of each name, as `actions/download-artifact` does for attestation
and publication, and requires it to be available. The gate records the
commit, trigger, run ID and attempt, the CMake presets of each leg, and the
selected and superseded artifact IDs with the selected digests in its job
summary and in the `fixed-tlv-full-evidence` artifact. Keep the
[Full inventory](../tests/check_full_run.py) in sync with the jobs.
Only this gate job has `actions: read` access.

Run `python3 -B -m unittest discover -s tests -p test_check_ci_gate.py`
to exercise successful, failed, skipped and cancelled results and profile
selection for each entry point. Run
`python3 -B -m unittest discover -s tests -p test_check_full_run.py` to
exercise the Full inventory, including a missing matrix leg, a failed
package check and an artifact from another run. For hosted validation,
inspect the PR run and the subsequent Main run against the matrix. To run
Full CI, choose **Actions → Full → Run workflow** and select the candidate
branch. To bind the run to a reviewed commit, also enter its full SHA in
`candidate_sha`. The `select` job stops the run if the branch has moved.
For release evidence, record a successful Full run for the exact `main`
candidate and retain the artifacts listed in the
[Full CI handoff](quality.md#full-ci-and-release-evidence).

To reproduce the build checks, follow the [header and package checks]
and [fixed TLV test commands]. For the Full CI header check on Ubuntu 24.04,
run `CC=clang-18 CXX=clang++-18 python3 tests/check_public_api.py`.
To reproduce `windows-package`, configure and test both Release linkages
for each architecture using the [CMake presets](testing.md#cmake-presets).
The Windows contract and package jobs call the [same workflow](../.github/workflows/windows-profile.yml)
at the caller's commit. To reproduce the Main `package` job, run
`python3 -B tests/check_release_artifact.py build/quality/distribution --ref HEAD --package-presets linux-static linux-shared`
on Ubuntu 24.04 with GCC 13.

To check workflow changes locally on Ubuntu 24.04 x86-64, open Bash at the
repository root and run `export RUNNER_TEMP="$(mktemp -d)"`. Execute the
commands from **Check workflow syntax and expressions**, **Install zizmor**,
and **Audit workflow security offline** in the [workflow analyzers]. These
steps verify the actionlint archive's SHA-256 before extraction and use pip
hash verification to install the zizmor wheel from
[the analyzer requirements](../.github/requirements-actions.txt).

## Release automation

The [Release workflow] uses the changelog extractor and signed-tag publisher
from `OpenTLV/.github` at `1cabcf831e6e9d2743ef2a45fe4d727759bff829`.
It checks out the release tools separately from the candidate. The
[organization release policy] defines the signing, tag protection and retry rules.

### Preview a candidate

1. Merge the candidate through the protected `main` branch. In
   `CHANGELOG.md`, put `## [<version>] - YYYY-MM-DD` above earlier
   releases and below the empty `## [Unreleased]` section. Include the version
   links in the changelog footer. Use the complete SemVer version, such as
   `0.1.0-rc.1` or `0.1.0`. Its numeric
   major, minor and patch must match the candidate's CMake project version.
2. Choose **Actions → Release → Run workflow**, select `main`, enter that
   `version` without a leading `v`, and leave `publish` unchecked. To
   preview a specific reviewed commit, also set `candidate_sha` to its
   full SHA. Preparation checks that GitHub reports the ref as protected
   (`GITHUB_REF_PROTECTED`), that it is `refs/heads/main` and that any
   supplied SHA matches the dispatch. It extracts the first dated section
   and resolves relative links against that commit.
3. Review the version, candidate SHA and extracted notes in the run summary, then
   check the result of `full-quality`. The Release run calls the
   [Full workflow] once at that same SHA and runs the online zizmor audit.
   A manual Full run uses the offline audit. A manual or weekly Full run on
   the same SHA cannot replace this call. The archive check builds
   and tests the source distribution for the requested version, including
   any prerelease suffix, and writes its `SHA256SUMS`. Keep the [Full CI evidence](quality.md#full-ci-and-release-evidence).
   A preview ends after Full CI, before attestation, the signing key or the
   publisher is used.

To rehearse locally, use Python 3.11 or newer, Git, GnuPG and a checkout
of `OpenTLV/.github` at the pinned commit above. From the candidate
repository, run the following in Bash with `release_tools` set to that
checkout's absolute path.

```bash
python3 -B tests/check_release_workflow.py "$release_tools"
python3 -B -m unittest discover -s tests -p test_release_assets.py
```

The rehearsal uses disposable candidate commits, a temporary signing key, a local
Git remote and an in-memory Releases API. Both the prerelease and stable cases
exercise the [recovery procedure](#publish-or-retry). The asset tests also
reject a corrupt download even when the API reports the expected digest.

### Configure the publisher

A repository administrator configures and verifies the following controls
before the first publication and after any change to them.

- Restrict the `release` environment to the single **Branch** rule `main`.
  Leave the tag rule list empty. Add this repository to the selected
  repositories of the organization release App and keep the App off branch
  bypass lists. Allow the pinned actions in the [Release workflow] and
  [publication workflow](../.github/workflows/publish.yml), including the
  `actions/attest` commit that `actions/attest-build-provenance` pins.
- In that environment set variables `RELEASE_APP_CLIENT_ID` and
  `RELEASE_SIGNING_FINGERPRINT`, and secrets `RELEASE_APP_PRIVATE_KEY`
  (an App PEM generated only for this repository) and `RELEASE_SIGNING_KEY`
  (armored OpenPGP secret key). Staging and finalization each request an App token
  scoped to this repository. Only staging requests workflow write access.
  Record the approved signing fingerprint, key owner and public verification
  key independently of the workflow. The release App needs **Contents** and
  **Workflows** write permissions so it can tag the tested commit even if
  workflow files on `main` change during the run. The workflow's default
  token has read-only contents permission.
- Apply the two active tag rulesets in the [organization release policy].
  Restrict updates and deletions on all tags with an empty bypass list.
  Restrict creation of `v*` tags with only the installed release App as an
  **Always allow** bypass actor. Keep both exclusion lists empty and verify
  the effective rules with an account that can inspect inherited rules and
  bypass actors.

On 2026-12-07 unauthenticated requests returned the following configuration.
The [ruleset inventory including organization rules] listed the active tag
rulesets `immutable-tags` (ID 28917646), which restricts updates and
deletions of all tags, and `create-release-tags` (ID 28917741), which
restricts creation of `refs/tags/v*`. Neither has exclusions. The
[release environment endpoint] reported a single **Branch** deployment
policy for `main`, with administrator bypass of its protection rules enabled.
These responses omit ruleset bypass actors and environment variables and
secrets. Check them with an account that can inspect them.

The [v0.1.0-rc.1 publication run] used this configuration. Its first
attempt stopped at attestation because the allowlist lacked the pinned
`actions/attest` commit. After that commit was allowed, the second attempt
attested the archive, signed `v0.1.0-rc.1` with the approved key, and
published the prerelease with its assets.

### Publish or retry

When the release is approved, dispatch **Release** on `main` with the
matching `version`, the approved full commit SHA in `candidate_sha`, and
`publish` checked. Preparation stops before Full CI if this SHA is missing
or if `main` advanced between approval and dispatch. A matching candidate
runs Full CI again. A failed Full call stops the run before attestation
and publication. Publication uses a single concurrency group for all
versions. The [publication workflow](../.github/workflows/publish.yml) uses the
protected `release` environment for staging and finalization.

After Full CI passes, the `attest` job checks the `fixed-tlv-source`
archive against its `SHA256SUMS` and the dispatch SHA and records its build
provenance. It is the only job with `id-token: write` and
`attestations: write`, and it has no access to the `release` environment.
Staging downloads the same immutable Full artifact ID and repeats the archive
check before it uses the signing key.

The publisher signs an annotated `v<version>` tag, verifies its signer,
embedded tag name and direct commit target, then pushes the verified
object to GitHub. The GitHub Release title is `OpenTLV <version>` and
its body comes from the dated changelog entry. A SemVer prerelease
component sets GitHub's prerelease flag. A version with only build
metadata is a final release. The publisher returns the verified release ID.
Staging uploads the archive and `SHA256SUMS` to the draft, reads them back
by asset ID and checks their bytes.
A separate read-only job runs both extracted package consumers. Finalization
checks the release metadata, signed tag object and asset digests again before
publishing that release ID.
See [checksums and provenance](release-artifacts.md#checksums-and-provenance).

After an interruption, choose **Re-run failed jobs** on the original run
to retain the reviewed SHA and the successful upstream jobs, even if `main`
has advanced. Retain the run and attempt IDs, version, candidate, Full artifact
ID and both expected digests. Use the observed remote state to interpret the retry.

| State after interruption | Expected recovery |
| --- | --- |
| No remote tag or release | Repeat the failed job. Staging validates the candidate and Full bytes before signing. |
| Signed remote tag only | Verify the fingerprint, embedded tag name and direct commit target. Reuse that object ID and create a draft. If the create response is lost, the publisher repeats the lookup. |
| Matching draft, possibly with one asset | Confirm the release ID, tag object, title, notes and prerelease flag. Stage only missing filenames. Download both assets by ID and compare their digests with Full. |
| Read-back or consumer check failed | The release stays in draft. Repeat the failed checks on the original bytes. Finalization requires successful consumers and repeats the remote tag, release and asset checks. |
| Publication response lost | Re-run the failed finalizer with its receipt. A matching published release passes by ID after both assets are downloaded and checked again. The retry performs no release writes. |

If tag identity, release metadata, asset inventory or bytes conflict, stop and
retain the observed IDs and digests for review. Keep protected tags, conflicting
drafts and published assets intact. If the original run artifacts have expired,
obtain a reviewed recovery decision before proceeding.

For `0.1.0`, complete [artifact integrity and provenance](https://github.com/OpenTLV/opentlv/issues/105)
and [hosted CI and readiness evidence](https://github.com/OpenTLV/opentlv/issues/106)
before the [final publication](https://github.com/OpenTLV/opentlv/issues/107).

### Immutable release rollout

The local rehearsal passed for `0.1.0-rc.1` and `0.1.0` on 2026-12-28
using the shared publisher pin above. For each version the signed tag survived
a failed create, the retry resumed the same draft ID after a partial upload,
and interrupted downloads left the draft private. Each asset was uploaded
once and publication occurred once, including retries after a lost publication
response. All 12 Library asset tests and all 12 shared publisher tests passed.

The table records the authenticated settings check and workflow review on 2026-12-28.

| Control | Observed configuration |
| --- | --- |
| Release immutability | `enabled: false`, `enforced_by_owner: false` from the [repository setting](https://api.github.com/repos/OpenTLV/opentlv/immutable-releases). |
| Tag and branch rules | Active tag ruleset 28917646 covers all tags, blocks updates and deletions, and has no bypass actors. Active tag ruleset 28917741 restricts creation of `refs/tags/v*` to the release App bypass (integration 5832221, always). Both have empty exclusions. Main ruleset 27461544 has an empty bypass list. |
| App and signing key | The environment client ID matches `opentlv-release` (5832221). Its installation uses selected repositories with Contents and Workflows write and Metadata read. The environment lists both expected secret names and its configured fingerprint matches the [published key fingerprint](release-artifacts.md#trust-model). |
| Protected environment and provenance | The only `release` deployment rule is branch `main`, with administrator bypass enabled. In the workflows, only staging and finalization use the environment. Both tokens select the current repository. Only staging requests Workflows write and imports the signing key. Full and the extracted consumers run outside the environment. Only attestation requests OIDC and attestations write. |

**Hosted verification and administrator rollout are pending.** Use an approved
disposable repository with a dedicated test App and key for hosted publication
exercises. Keep all test tags and releases there. The remaining checks gate
adoption of the revised publication path and release immutability. A v0.3.0
candidate using an unaffected, already approved workflow follows its existing
[acceptance procedure](release-verification-v0.3.0.md#hosted-evidence-and-release-blockers).

1. Apply the publisher controls above in the disposable repository. Preview,
   then publish reviewed prerelease and stable candidates. Hold finalization
   for review so the administrator can inspect the draft ID, both uploaded
   assets, downloaded digests, provenance and successful consumers before
   publication. Use the [organization release policy] for the tag ruleset checks.
2. With staging verified, enable **Settings → General → Releases → Enable
   release immutability** in the disposable repository. Publish a fresh test
   version and re-run publication on its original SHA. Confirm the release
   API reports `draft: false` and `immutable: true`, the tag object and asset
   IDs and digests match, and the archive passes [download and provenance
   verification](release-artifacts.md#verify-a-downloaded-release).
3. Retain the disposable repository, run attempts, candidate and tag object
   IDs, signing fingerprint, release and asset IDs, digests, and verification
   results. After review, a Library administrator can enable the setting and
   record the actor, UTC time, and authenticated read-back from
   `GET /repos/OpenTLV/opentlv/immutable-releases`. Expect `enabled: true`
   and record `enforced_by_owner`. Verify the first scheduled production
   release by ID as in step 2 and attach the results to the
   [release handoff](https://github.com/OpenTLV/opentlv/issues/230).

## CodeQL coverage

The [maintainer audit] recorded the assignment of `OpenTLV-org-config-1`
to this repository. GitHub runs CodeQL through default setup. On
2026-11-25, the [CodeQL run on main] at `2ff402e` completed analysis for
GitHub Actions and Python. Its job list contained no C/C++ analysis.
Public API requests for the [default setup configuration], attached
[organization security configuration] and [analysis results] required
authentication. The effective organization settings, C/C++ findings and
dismissals could not be verified in this audit.

A repository admin, security manager or organization owner can enable C/C++
in **Settings → Advanced Security → CodeQL analysis → View CodeQL
configuration → Edit**. Under **Languages**, add C/C++ alongside the enabled
languages and save. Saving starts an analysis. If an enforced organization
configuration controls this setting, its owner must make the change.
Default setup uses build mode `none` for C/C++ and infers include paths
and compiler flags. [GitHub's default setup instructions] · [C/C++ build modes]

For v0.1.0 release evidence, record the analyzed `main` commit, the
successful C/C++ analysis run and its query suite. In **Security and
quality → Code scanning → Tool status**, download the analyzed-files CSV
and check extraction for `src/core/`, `src/io/` and the public headers in
`include/opentlv/`.
Record missing coverage and extraction warnings. Review alerts and
dismissals on the same revision, including the rationale for any accepted
finding. Keep sensitive details in the private reporting channel described
in the [security policy]. The managed CodeQL run has its own status outside
`fixed-tlv-quality`. [Tool status and file coverage]

[CodeQL run on main]: https://github.com/OpenTLV/opentlv/actions/runs/45643501512
[default setup configuration]: https://api.github.com/repos/OpenTLV/opentlv/code-scanning/default-setup
[organization security configuration]: https://api.github.com/repos/OpenTLV/opentlv/code-security-configuration
[analysis results]: https://api.github.com/repos/OpenTLV/opentlv/code-scanning/analyses
[GitHub's default setup instructions]: https://docs.github.com/en/code-security/how-tos/find-and-fix-code-vulnerabilities/manage-your-configuration/edit-default-setup
[C/C++ build modes]: https://docs.github.com/en/code-security/reference/code-scanning/codeql/build-options-for-compiled-languages
[Tool status and file coverage]: https://docs.github.com/en/code-security/how-tos/find-and-fix-code-vulnerabilities/manage-your-configuration/use-the-tools-status-page-for-code-scanning

## Actions and dependency security

The [maintainer audit] recorded the following repository settings by
2026-11-17. The Actions and Dependabot settings require authenticated access
for a fresh inspection.

| Control | Verified setting |
| --- | --- |
| Allowed actions | Organization actions plus `actions/checkout@*` and `actions/setup-python@*`. Actions must be pinned to full commit SHAs. |
| Allowed release actions | On 2026-12-07 the allowlist also permitted `actions/upload-artifact`, `actions/download-artifact`, `actions/create-github-app-token`, `actions/attest-build-provenance` and `actions/attest` at the exact commits that the [Release workflow] and [PR workflow] pin. See [allowlist updates](#allowlist-updates). |
| Default `GITHUB_TOKEN` | Read access to contents and packages. The option allowing GitHub Actions to create or approve pull requests is disabled. |
| Fork workflows | All external contributors require approval. |
| Dependency security | Dependency graph, Dependabot alerts, and Dependabot security updates enabled. |

On 2026-11-23, GitHub returned the repository's [dependency graph export] and
reported [private vulnerability reporting] enabled. The public [Advisories page]
displayed **Report a vulnerability**. Opening the form as a signed-in
non-maintainer remains unverified. [Reporting verification]

### Allowlist updates

The allowlist names exact commits for actions outside the organization.
Before merging a change to one of those pins, including a Dependabot
update, have the allowlist owner add the new commit. For
`actions/attest-build-provenance`, also add the `actions/attest` commit
that its `action.yml` pins. Pull request checks do not run the Release
workflow, so a missing entry appears only when a Release run starts. A
disallowed action in the Release, Full, PR or Main workflow ends the run with
`startup_failure` and no jobs. A disallowed `actions/attest` commit stops
the `attest` job. Keep earlier commits allowed while a failed Release run
may still be re-run, because a re-run uses the workflow files of its
original commit.

[adoption guide]: https://github.com/OpenTLV/.github/blob/main/docs/adoption.md
[Community Standards]: https://github.com/OpenTLV/opentlv/community
[security policy]: https://github.com/OpenTLV/opentlv/security/policy
[community support destination]: https://github.com/OpenTLV/opentlv/discussions/categories/q-a
[Adoption record]: https://github.com/OpenTLV/.github/blob/main/docs/adoption.md#follow-up-evidence-and-remaining-checks
[repository labels]: https://github.com/OpenTLV/opentlv/labels
[Form verification]: https://github.com/OpenTLV/.github/issues/42
[effective rules for main]: https://api.github.com/repos/OpenTLV/opentlv/rules/branches/main
[ruleset inventory including organization rules]: https://api.github.com/repos/OpenTLV/opentlv/rulesets?includes_parents=true
[repository ruleset]: https://github.com/OpenTLV/opentlv/rules/27461544
[maintainer audit]: https://github.com/OpenTLV/.github/issues/10
[governance baseline]: https://github.com/OpenTLV/.github/blob/main/docs/governance.md
[PR workflow]: ../.github/workflows/pr.yml
[Main workflow]: ../.github/workflows/main.yml
[workflow analyzers]: ../.github/workflows/workflow-analyzers.yml
[Full workflow]: ../.github/workflows/full.yml
[Release workflow]: ../.github/workflows/release.yml
[release environment endpoint]: https://api.github.com/repos/OpenTLV/opentlv/environments/release
[v0.1.0-rc.1 publication run]: https://github.com/OpenTLV/opentlv/actions/runs/47801055515
[organization release policy]: https://github.com/OpenTLV/.github/blob/1cabcf831e6e9d2743ef2a45fe4d727759bff829/docs/releases.md
[GitHub's job results]: https://docs.github.com/en/actions/reference/workflows-and-actions/contexts#needs-context
[header and package checks]: architecture.md#verification
[fixed TLV test commands]: testing.md
[dependency graph export]: https://api.github.com/repos/OpenTLV/opentlv/dependency-graph/sbom
[private vulnerability reporting]: https://api.github.com/repos/OpenTLV/opentlv/private-vulnerability-reporting
[Advisories page]: https://github.com/OpenTLV/opentlv/security/advisories
[Reporting verification]: https://github.com/OpenTLV/.github/issues/28
