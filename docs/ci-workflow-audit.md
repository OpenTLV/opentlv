# CI coverage and timing baseline for v0.3.0

The [Phase 2 placement decision](#phase-2-placement-decision) records the current
check matrix, hosted measurements and remaining evidence gaps. The baseline
below records the starting point for the comparison.

Documentation PRs waited a median **13m20s** for the required check. Native PRs that passed on the first attempt waited **14m18s**. In each sample the last worker was either Linux verification or first-party analysis. Windows and Callgrind consumed runner time in parallel. Keep both in PR during the workflow split. [Audit scope](https://github.com/OpenTLV/opentlv/issues/220) · [Workflow architecture](https://github.com/OpenTLV/opentlv/issues/219)

## Merge and release decisions

The active `main-protection` ruleset requires an up-to-date branch and one status context, `fixed-tlv-quality` from GitHub Actions (app ID `15368`). PR #217 shows that exact check and source on its head revision. The rule also requires a PR, signed commits, resolved review threads and a merge commit. The configured approving review count is zero. Deletion and force pushes are blocked. [Effective rules](https://api.github.com/repos/OpenTLV/opentlv/rules/branches/main) · [Ruleset 27461544](https://github.com/OpenTLV/opentlv/rules/27461544) · [PR check runs](https://api.github.com/repos/OpenTLV/opentlv/commits/9ee6af65080aa3f8db8e1cb8ded08e7585b6cd08/check-runs)

GitHub's managed CodeQL ran `Analyze (c-cpp)`, `Analyze (actions)` and `Analyze (python)`, with a separate `CodeQL` result. Preserve managed PR and Main analysis. It runs outside the aggregate and the ruleset names only the aggregate. Release review collects CodeQL results, extraction coverage and alert dispositions for the candidate SHA separately. [PR analysis](https://github.com/OpenTLV/opentlv/actions/runs/49588759533) · [Main analysis](https://github.com/OpenTLV/opentlv/actions/runs/49759110982) · [CodeQL evidence](governance.md#codeql-coverage)

### Where each entry point verifies the revision

The current columns below describe the [audited Fixed TLV workflow](https://github.com/OpenTLV/opentlv/blob/4199cd2d13070e3ee3ce630dca1765c8b76bcd26/.github/workflows/fixed-tlv.yml) and [Release workflow](https://github.com/OpenTLV/opentlv/blob/4199cd2d13070e3ee3ce630dca1765c8b76bcd26/.github/workflows/release.yml). The phase-one column is the proposed assignment for review. The workflows and gate at `3dd26a4b` match the audited definitions.

| Entry point | Current execution and failure behavior | Phase-one owner and evidence |
| --- | --- | --- |
| PR to main | Tests the proposed merge, including documentation changes. Eight parallel worker legs must pass before the gate. A newer run may cancel its predecessor. | PR owns the same workers, artifacts, offline audit and exact required status. Keep one result per proposed merge. Prose classification and any further tier changes have separate review in [#226](https://github.com/OpenTLV/opentlv/issues/226) and [#227](https://github.com/OpenTLV/opentlv/issues/227). |
| Push to main | Repeats PR worker coverage on the merged SHA with the online audit. Its gate reports after merge. Each push has its own concurrency group. | Main owns build, install and relocation on the merged SHA, independent C99/C++17 consumer compilation and execution, and the online workflow checks. Keep managed CodeQL. The worker table identifies the proposed duplications to remove from push. Give Main its own gate and cancel superseded Main runs independently. Prioritize a failing current Main before feature work. |
| Manual Full | Selected ref and SHA, all ten worker legs, offline audit, aggregate and Full artifacts. | Full owns the same checks and evidence for the selected SHA. Preserve a distinct run identity and record the selected profiles. |
| Weekly Full | Monday 06:43 UTC on the default branch, all ten legs and the online audit on main. | Full owns the scheduled run with the same evidence and failure policy. |
| Release preview | Protected-main dispatch. Prepare checks the ref, any supplied candidate SHA, CMake version and first dated changelog section. Its success starts one local Full call with the release version, dispatch SHA and online audit. The preview ends at the Full gate. Attest and publish skip intentionally. | Release owns preparation and calls Full once in this dispatch. Keep the verified versioned archive and checksums. A failed prepare or Full blocks the downstream path. A separate weekly or manual Full cannot substitute for this call. |
| Release publication | Requires the supplied candidate SHA to match. Prepare → Full → attest → publish. Attest downloads the Full archive, checks the checksum, version and embedded commit, then signs provenance with OIDC. Publish depends on both successful Full and attest, runs serially in the release environment, downloads and verifies the same bytes, prepares notes, signs the tag, creates the release, attaches and verifies assets. | Release owns the same dependency chain. Keep write credentials confined to their jobs, full action pins and read-only builds. Matching tags/releases/assets allow a failed-job retry on the same SHA. Conflicts stop publication. The current publisher makes the release public before attaching assets. Draft staging and retry validation belong to the subsequent release work. |

### Workers and artifacts

All selected workers block the applicable aggregate. `always()` gives the gate all seven direct job IDs, including the rolled-up matrix results. It requires the exact set and expected conclusion for the event. Failure, cancellation, a missing or extra ID, malformed result or unexpected skip fails validation. The only expected skipped worker is `windows-package` on PR and push. All three matrices disable fail-fast. A cancelled workflow cannot supply a passing check for the new revision. [Gate](../tests/check_ci_gate.py) · [Gate regression cases](../tests/test_check_ci_gate.py)

| Current worker or matrix | Required work and evidence | Assignment after the split |
| --- | --- | --- |
| `fixed-tlv` (Ubuntu x64) | GCC public headers and GCC Debug/Release, Clang Release and Clang Debug ASan/UBSan contracts (`ctest-reports`). Two GCC/gcov coverage reports must match and meet thresholds (`coverage-reports`). Runs symbol and benchmark-parser tests, reproduces the archive, verifies its checksum and commit, and exercises extracted static/shared packages, symbols and consumers. Builds fuzz targets, replays seeds and runs bounded mutation. A failing fuzz step retains available inputs as `fixed-tlv-fuzz-failures`. Memcheck uses the GCC Debug build and checks negative controls (`fixed-tlv-memcheck`). | PR and Full keep the complete sequence. Full adds Clang public headers, repeated GCC Release case inventory and `fixed-tlv-source` (verified tarball and `SHA256SUMS`). Main specializes the package check in the entry-point table. |
| `resource-usage` (Ubuntu, static and shared) | Allocation probes and matching footprints from two clean Release builds. Each leg retains checks, settings and compiler commands in `fixed-tlv-resource-usage-static` or `fixed-tlv-resource-usage-shared`. | Both legs in PR and Full. Omit duplicate push probes. |
| `callgrind` (Ubuntu) | Collects candidate and reviewed-baseline counts, size and timing. Instruction or footprint growth fails the comparison. Wall-time changes are advisory. Retains raw candidate profiles in `callgrind-instruction-counts` and both revisions' results in `fixed-tlv-performance`. Full adds the paired Document/structural IO comparison. Its collection must succeed, and its deltas have no regression budget. | PR and Full retain comparison and evidence. Omit the repeated push comparison. |
| `windows-contracts` (Windows 2022) | MSVC Win32 Release and x64 Debug, ABI and native-size cases. Retains `ctest-reports-x86` and `ctest-reports-x64`. Full repeats contracts and compares the passing case inventory on each architecture. | Both legs in PR and Full. Omit duplicate push contracts. |
| `windows-package` (Windows 2022) | Full runs Win32 and x64. Each leg verifies static and shared symbols and C99/C++17 consumers. Together with Linux, the package evidence covers source inclusion, FetchContent, build-tree, installed and relocated consumers, including C++ ABI cases. Results are in job logs. | Both legs in every Full, including Release. PR and push currently skip the matrix. |
| `first-party-analysis` (Ubuntu) | Installs pinned tools, runs formatting, clang-tidy and Cppcheck with C99/C++17 probes and negative controls. Diagnostics are in the job log. | PR and Full. Omit duplicate push analysis while preserving managed CodeQL. |
| `workflow-analyzers` (Ubuntu) | Gate and release-asset regression tests, actionlint, zizmor and signed prerelease/final rehearsal against a local remote. Exactly one zizmor mode runs. PR and standalone manual Full use offline mode. Push, scheduled main and Release-called Full on main use online mode. | PR, Main and Full retain the appropriate mode, regression tests and rehearsal. The release call inherits the dispatch event and supplies the release version. |
| `quality-gate` (Ubuntu) | Emits `fixed-tlv-quality` after inspecting all direct dependencies. The release caller consumes the reusable workflow's success. | Keep one authoritative check with that name and app on PR. Main and Full each validate their own complete inventory. |

Required report uploads use the producer's outcome so available diagnostics can survive a failed check. Missing files fail required uploads. Fuzz reproducer upload warns if no input is available. Full sign-off also requires the expected files and job logs on the **same SHA**, including the repeated ABI case inventories, source archive, performance baseline and candidate revisions, and managed analysis. Record run, attempt and artifact IDs before expiry. [Full evidence checklist](quality.md#full-ci-and-release-evidence) · [Candidate acceptance](release-verification-v0.3.0.md#hosted-evidence-and-release-blockers)

## Timing budgets and baseline

Retain the five proposed p50 targets as engineering goals for the split and optimization work. They add no CI timeouts or skip permissions. The PR medians miss both targets. The other sampled paths fit their budgets, with limited evidence for Full and Release. Compare the same change classes and runner profiles after the split, report p90 even when it misses the p50 target, and review any remaining gap before sign-off. [Follow-up measurement](https://github.com/OpenTLV/opentlv/issues/227)

| Successful first-attempt cohort | n | p50 target | Observed p50 | Observed p90 | Total runner minutes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Documentation PR | 3 | 1:00 | 13:20 | 17:10 | 93.85 |
| Native PR | 3 | 10:00 | 14:18 | 14:48 | 100.75 |
| Main, merged native and documentation changes | 6 | 20:00 | 12:24 | 16:21 | 182.28 |
| Manual Full | 1 | 40:00 | 13:03 | 13:03 | 38.97 |
| Weekly Full | 1 | 40:00 | 10:46 | 10:46 | 33.68 |
| Release preview | 1 | 60:00 | 12:33 | 12:33 | 39.00 |
| Release publication | 1 | 60:00 | 14:25 | 14:25 | 37.12 |

Durations are minutes:seconds. Each PR observation uses the final submitted head of the named PR. #213 changed Markdown, while #218 and #231 also changed evidence JSON. All three touched the changelog. This cohort measures documentation work under the current full PR policy. Eligibility for a future prose-only path remains unmeasured. The native sample covers Core, IO and Document. BER (#217) required two attempts and is broken out below. Earlier heads, superseded runs and cancelled attempts are excluded from the successful-first-attempt figures. Main uses the four matched native merges and two documentation merges. Their separate medians are 11m44.5s and 14m38.5s.

The manual Full is paired with the #231 PR head. The weekly run predates the native changes. The two Release observations are a matched preview/publication pair from v0.2.0. Their worker topology matches the inventory, but source workload differs, as do the coverage failure handling and analysis timeout at the audited revision. These runs describe their entry points and cannot establish v0.3.0 candidate qualification. No post-split run, versioned v0.3.0 release pair or reliable tail estimate is available here.

### Measurement method

- Use the Actions run's UTC `created_at` on attempt 1 and the attempt's `run_started_at` on a retry. End at `fixed-tlv-quality.completed_at` for PR, Main and standalone Full, at the called Full gate for preview and at `publish.completed_at` for publication. For a failed attempt use the failed gate. PR latency measures when CI provided the required result. Review, conversation resolution, branch updates, the merge click and time before run creation are outside that interval.
- For each attempt fetch `GET /repos/OpenTLV/opentlv/actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100`. Follow pagination if needed. Keep executed job intervals from that attempt, including the gate and failed jobs. Drop skipped placeholders and previously completed jobs reused by a retry. The commit links below identify API `head_sha`. PR jobs check out the event's proposed merge SHA, while push, Full and Release use their event SHA.
- **Initial wait** is time to the earliest executed job's `started_at`. **Idle** is wall time with no job executing, including initial wait and gaps between dependent jobs. **Runner minutes** sum all job durations in seconds before dividing by 60, without billing multipliers or rounding each job. **Overlap** is that sum minus the union of job intervals. Wall time equals idle plus the union. Runner and overlap totals cover repository workflows, excluding independent managed CodeQL and external sign-off.
- Job timestamps expose scheduling intervals but cannot attribute every second to runner scarcity, dispatch or approval. Record any documented approval request and decision as a separate elapsed interval, subtract that wait for an execution-budget comparison and retain the contributor's gross wait. External-fork approval before run creation and human candidate approval before Release dispatch are unmeasured. The publication sample has an empty approval history and the release environment exposes a branch policy. The four seconds between attest completion and publish start count as scheduling. [Publication approval history](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/49252371347/approvals)
- Compute p50 as the median in seconds (average the middle pair for even n). For p90 sort elapsed seconds and take rank `ceil(0.90 × n)`, starting at one. Use the same definitions after the split. Report retry frequency and first-submission-to-green alongside successful-attempt percentiles. Here p90 is the maximum of each small sample. A single observation establishes only that run's duration.

### Run ledger

Initial wait and total idle are seconds. The last worker is the last Full/PR/Main dependency to finish before the gate. **Linux** denotes `fixed-tlv` and **Analysis** denotes `first-party-analysis`. For Release the dependency chain also includes prepare before the workers and, on publication, attest and publish after the gate.

| Change or trigger | Run / attempt | Commit | Initial / idle | Last worker | Elapsed | Runner min | Overlap |
| --- | --- | --- | ---: | --- | ---: | ---: | ---: |
| Docs #213 | [49288902968/1](https://github.com/OpenTLV/opentlv/actions/runs/49288902968/attempts/1) | [`38cecf9a`](https://github.com/OpenTLV/opentlv/commit/38cecf9a84475e6a2c45da22a835618363209b9b) | 27 / 30 | Linux | 13:20 | 25.52 | 12:41 |
| Docs #218 | [49603660829/1](https://github.com/OpenTLV/opentlv/actions/runs/49603660829/attempts/1) | [`44cf92fe`](https://github.com/OpenTLV/opentlv/commit/44cf92fee76d392cdbb5f0e3661ec88bfd4ef8d2) | 3 / 6 | Analysis | 17:10 | 38.92 | 21:51 |
| Docs #231 | [49765353993/1](https://github.com/OpenTLV/opentlv/actions/runs/49765353993/attempts/1) | [`e7881972`](https://github.com/OpenTLV/opentlv/commit/e7881972f1c8bc5e48d1446658c0f1d75503bad6) | 30 / 33 | Linux | 13:03 | 29.42 | 16:55 |
| Native #214 | [49528899660/1](https://github.com/OpenTLV/opentlv/actions/runs/49528899660/attempts/1) | [`58f56350`](https://github.com/OpenTLV/opentlv/commit/58f5635014f9a535b3288144bb67b1648c23c039) | 2 / 4 | Analysis | 14:18 | 36.03 | 21:48 |
| Native #215 | [49548049459/1](https://github.com/OpenTLV/opentlv/actions/runs/49548049459/attempts/1) | [`6dcc7f91`](https://github.com/OpenTLV/opentlv/commit/6dcc7f91e2bb487a4e7fc4d8dbc26763f182bc3b) | 25 / 28 | Linux | 13:18 | 33.12 | 20:17 |
| Native #216 | [49575866349/1](https://github.com/OpenTLV/opentlv/actions/runs/49575866349/attempts/1) | [`cf291984`](https://github.com/OpenTLV/opentlv/commit/cf291984f5301a3280e78d89128cbcd80f861b44) | 27 / 30 | Linux | 14:48 | 31.60 | 17:18 |
| Native #217 (failed) | [49588771924/1](https://github.com/OpenTLV/opentlv/actions/runs/49588771924/attempts/1) | [`9ee6af65`](https://github.com/OpenTLV/opentlv/commit/9ee6af65080aa3f8db8e1cb8ded08e7585b6cd08) | 3 / 8 | Analysis | 16:03 | 26.75 | 10:50 |
| Native retry | [49588771924/2](https://github.com/OpenTLV/opentlv/actions/runs/49588771924/attempts/2) | [`9ee6af65`](https://github.com/OpenTLV/opentlv/commit/9ee6af65080aa3f8db8e1cb8ded08e7585b6cd08) | 5 / 8 | Linux | 12:42 | 12.57 | 0:00 |
| Main #214 | [49535037390/1](https://github.com/OpenTLV/opentlv/actions/runs/49535037390/attempts/1) | [`ac6df354`](https://github.com/OpenTLV/opentlv/commit/ac6df3541649ea2bed880a04959891d3d83a71d4) | 3 / 5 | Linux | 9:49 | 23.47 | 13:44 |
| Main #215 | [49550993046/1](https://github.com/OpenTLV/opentlv/actions/runs/49550993046/attempts/1) | [`c065e81f`](https://github.com/OpenTLV/opentlv/commit/c065e81f2de1c1adcadfd4e023759ee959a32cad) | 3 / 6 | Linux | 11:52 | 28.35 | 16:35 |
| Main #216 | [49579314519/1](https://github.com/OpenTLV/opentlv/actions/runs/49579314519/attempts/1) | [`6299e8b3`](https://github.com/OpenTLV/opentlv/commit/6299e8b385c687da2efd9e791ad4b2c0b1f14216) | 2 / 4 | Analysis | 11:37 | 28.63 | 17:05 |
| Main #217 | [49597021699/1](https://github.com/OpenTLV/opentlv/actions/runs/49597021699/attempts/1) | [`4199cd2d`](https://github.com/OpenTLV/opentlv/commit/4199cd2d13070e3ee3ce630dca1765c8b76bcd26) | 3 / 6 | Analysis | 14:03 | 32.53 | 18:35 |
| Main #218 | [49759113252/1](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/attempts/1) | [`1956bbd1`](https://github.com/OpenTLV/opentlv/commit/1956bbd1f953ea7cda62363f788618a053b75a2c) | 3 / 6 | Analysis | 16:21 | 36.40 | 20:09 |
| Main #231 | [49768274960/1](https://github.com/OpenTLV/opentlv/actions/runs/49768274960/attempts/1) | [`3dd26a4b`](https://github.com/OpenTLV/opentlv/commit/3dd26a4b875dd57916b50dd3a84d3d17dff0621a) | 3 / 6 | Linux | 12:56 | 32.90 | 20:04 |
| Manual Full | [49765789722/1](https://github.com/OpenTLV/opentlv/actions/runs/49765789722/attempts/1) | [`e7881972`](https://github.com/OpenTLV/opentlv/commit/e7881972f1c8bc5e48d1446658c0f1d75503bad6) | 4 / 7 | Linux | 13:03 | 38.97 | 26:02 |
| Weekly Full | [49448760023/1](https://github.com/OpenTLV/opentlv/actions/runs/49448760023/attempts/1) | [`13ad6ce9`](https://github.com/OpenTLV/opentlv/commit/13ad6ce906f8455672e092076dc6581edee91b4a) | 3 / 6 | Linux | 10:46 | 33.68 | 23:01 |
| Release preview | [49249559363/1](https://github.com/OpenTLV/opentlv/actions/runs/49249559363/attempts/1) | [`63cde84f`](https://github.com/OpenTLV/opentlv/commit/63cde84f5b7f7f45785e29eff58e30c5bb7caf4c) | 4 / 9 | Analysis | 12:33 | 39.00 | 26:36 |
| Release publish | [49252371347/1](https://github.com/OpenTLV/opentlv/actions/runs/49252371347/attempts/1) | [`63cde84f`](https://github.com/OpenTLV/opentlv/commit/63cde84f5b7f7f45785e29eff58e30c5bb7caf4c) | 5 / 17 | Linux | 14:25 | 37.12 | 22:59 |

On #217 the first Linux job failed and the gate reported failure at 16:40:26 UTC. The retry started at 16:40:38 and reran Linux and the gate. The already successful workers appear in the attempt response with their original timestamps. From run creation to the passing gate was **28:57**, including the 12-second retry decision gap. Both attempts together used **39.32 runner minutes**. Across all four named native heads, time from creation to the first passing result had p50 **14:33** and p90 **28:57**.

### Recalculate PR #214

Run creation was 11:24:34 UTC. Win32 started at 11:24:36. Analysis ran 11:24:37–11:38:45, including 2m15s installing tools and 11m47s running the checks. Linux finished at 11:37:40. The gate ran 11:38:47–11:38:52. The critical sequence from creation is **3 + 848 + 2 + 5 = 858 seconds**. The first second of the analysis start delay already had a Windows runner working. The nine executed job durations sum to **2,162 seconds** (36.03 runner minutes), with **854 seconds** of occupied wall time, **1,308 seconds** of overlap and **4 seconds** idle. [Attempt job timestamps](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/49528899660/attempts/1/jobs?per_page=100)

On #216 the Linux worker instead took 14m06s. Its sequential steps included 1m15s for GCC contracts, 2m36s for fuzz replay and mutation, and 5m41s for Memcheck using the Debug build. Moving a short parallel Windows or Callgrind job would save runner minutes on these runs without bringing forward the required result. For publication the observed chain was prepare → Linux → gate → attest → publish, with runner scheduling between stages. [PR #216 steps](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/49575866349/attempts/1/jobs?per_page=100) · [Publication jobs](https://github.com/OpenTLV/opentlv/actions/runs/49252371347)

### First-party analysis timing

On PR #217 attempt 1, the analysis worker started 3s after workflow creation
and ran for 15m49s (15.82 runner minutes). Checkout took 1s, tool installation
54s and the analysis step 14m44s. From the tool start messages, formatting took
0.8s, clang-tidy 783s and Cppcheck about 90s. The longest invocation was
clang-tidy C++17 at 768s.
About 710s of clang-tidy time fell between processing a C++ test source under
`tests/` and starting the next input. The quality tests took 2.1s.
[PR #217 analysis log](https://github.com/OpenTLV/opentlv/actions/runs/49588771924/job/152712848924)

The local comparison uses the sources at `d2d2185`. Expanding the baseline
and candidate commands into (file, tool, arguments) entries gives the same
587 entries with the same multiplicities. Formatting covers 181 files. Each
static analyzer covers 72 C99 and 131 C++17 inputs, including public headers
in both modes and the ABI probes through their configured consumers.

On 2026-12-28, each version ran `python3 -B tests/run_quality.py analysis`
once on the same four logical CPUs in Ubuntu 26.04 under WSL2. The serial run
went first. Both used the pinned tools, the same cached dependency archives
and fresh CMake work directories. Filesystem caches could carry over.
Elapsed time covers header configuration, all three tools and the quality
tests. Local runner minutes are elapsed seconds divided by 60 for the one
occupied runner. The parallel groups share that runner. Both versions use one
checkout and one tool installation in CI. The local runs exclude those steps
and GitHub queue time.

| Local measurement | Serial | Parallel |
| --- | ---: | ---: |
| Complete analysis command | 26m16.86s | 7m12.22s |
| Total local runner minutes | 26.28 | 7.20 |
| Formatting | 3.80s | 3.35s |
| Clang-tidy | 1,377.17s | 380.29s |
| Cppcheck | 151.51s | 69.51s |
| Longest group | C++17 clang-tidy, 1,348.45s | C++17 clang-tidy group 9 of 12, 155.64s |

The serial tool timings include version checks. Parallel tool timings span
the first group start to the last group finish for that tool and overlap.
Both commands passed. Their clang-tidy logs contained the same 203 input
paths including repeated paths for dual-language headers. The parallel run
passed all 19 quality tests, including the C99 and C++17 failure controls.
The single local pair saved 19m05s. Hosted candidate queue and execution
times remain unmeasured.

### Linux verification timing

PR and Full split contracts, Memcheck, coverage, package verification and
fuzzing across four Linux jobs at the event SHA. `fixed-tlv` keeps the
GCC Debug and Release, Clang Release and Clang sanitizer contracts on one
runner. Each profile writes to its own directory in `ctest-reports`. Full
also requires the repeated GCC Release reports. Memcheck then runs the four
existing GCC Debug binaries. This grouping avoids another GCC build or a
binary transfer and gives the CTest artifact one producer.

The other three jobs use separate build trees. `linux-coverage` makes two
clean instrumented builds, enforces the production gates on each and compares
the reports. `linux-package` builds and tests both linkage modes from the
extracted archive and verifies its checksum and commit. Full uploads those
same files as `fixed-tlv-source`. `linux-fuzz` builds all six Clang targets,
replays the seeds and runs bounded mutation. A failing fuzz step uploads
available inputs from its own runner. The aggregate requires all four jobs.

The local comparison runs the Full Linux steps at `07aa1bc` under Ubuntu
26.04.1 on WSL2. Each worker starts with a fresh clone, three logical CPUs
and the same cached GoogleTest archive. The four concurrent workers use
disjoint CPU sets. The parallel run went first, so filesystem caches could
carry over. Both runs use GCC/gcov 13.4.0, Clang 18.1.8 and Valgrind 3.26.0.
Hosted CI requires GCC/gcov 13.3.0 and Valgrind 3.22.0.

| Local Full Linux workload, one run per layout | Serial | Parallel |
| --- | ---: | ---: |
| Elapsed time until all Linux checks finished | 18m52.65s | 13m27.36s |
| Sum of occupied worker minutes | 18.88 | 22.74 |

The Linux critical path shortened by 5m25s (29%) and consumed 3.86 more
runner minutes. Contracts and Memcheck took 13m27s, coverage 2m23s, package
verification 3m07s and fuzzing 3m47s. Timings include local checkouts and
the common build and verification steps. Tools were preinstalled. The new
report-presence check ran separately on the resulting files. Hosted setup,
artifact transfers, queueing and the other PR workers are outside this
measurement. Every check still runs in its assigned tier.

Both runs passed 485 cases in each of the five Linux contract runs, with
matching case lists and JUnit outcomes. All four coverage files matched,
with 2,729 lines, 2,162 branch outcomes after exclusions and 82 public API
entries covered. Both runs completed all six fuzz targets. Memcheck passed
its three controls and the same 482 suite cases. The two verified source
archives and their checksum files were byte-identical.

In isolated failure checks, withholding a Clang JUnit file failed the PR
report check with the missing path. Withholding the repeat directory did
the same in Full. A GCC notes file without execution counts failed coverage.
A Memcheck wrapper that returned success for the undefined-byte control
failed verification and left its diagnostic log. A synthetic libFuzzer
target that rejects a one-byte marker failed during bounded mutation.
The input remained in `fuzz-failures/reader/` and replay exited with status
77. The PR and Full gate tests also rejected failed, skipped and missing
workers and missing required Full artifacts.

### Time to the required PR check

These hosted baselines precede prose classification. Replaying the PR
base and head locally selects prose for #232 and native for #238.
Both first attempts produced one successful `fixed-tlv-quality` job.
Elapsed time includes runner queueing, from workflow creation to that
job's completion.

| PR and head | Run / attempt | Created (UTC) | Required check completed (UTC) | Elapsed |
| --- | --- | --- | --- | ---: |
| Prose #232, `088d1960` | [50755897473/1](https://github.com/OpenTLV/opentlv/actions/runs/50755897473/attempts/1) | 2026-12-21 07:59:27 | 08:14:26 | 14m59s |
| Native #238, `1334df51` | [52288986562/1](https://github.com/OpenTLV/opentlv/actions/runs/52288986562/attempts/1) | 2026-12-28 11:50:56 | 11:57:17 | 6m21s |

### Hosted validation with prose classification enabled

| PR and head | Run / attempt | Created (UTC) | Required check completed (UTC) | Elapsed | Gate |
| --- | --- | --- | --- | ---: | --- |
| Native #239, `d1988e00` | [52291890019/1](https://github.com/OpenTLV/opentlv/actions/runs/52291890019/attempts/1) | 2026-12-28 12:09:31 | 12:18:59 | 9m28s | success |
| Prose #240, `05df2e25` | [52297960148/1](https://github.com/OpenTLV/opentlv/actions/runs/52297960148/attempts/1) | 2026-12-28 12:46:31 | 12:46:51 | 20s | success |

The native PR ran classifier, workflow analysis and all applicable native
workers successfully. Only the Windows package matrix skipped, as required
for PR CI. The Linux contracts and Memcheck worker was the last dependency
to finish. [Attempt job timestamps](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/52291890019/attempts/1/jobs?per_page=100)

The prose PR changed only this allowlisted document. `classify`,
`workflow-analyzers / verify` (including documentation links, actionlint
and offline zizmor) and `fixed-tlv-quality` succeeded. The exact skipped
workers were `fixed-tlv`, `linux-coverage`, `linux-package`, `linux-fuzz`,
`resource-usage`, `callgrind`, `first-party-analysis`, Windows contracts
and Windows packaging. These conclusions match the
[PR selection rules](governance.md#continuous-integration).
[Attempt job timestamps](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/52297960148/attempts/1/jobs?per_page=100)

Compared with the #232 baseline, the observed prose latency decreased by
14m39s (97.8%). Single-run observations are not estimates of p50 or p90.

## Phase 2 placement decision

Keep Memcheck, bounded fuzzing, source analysis, Windows contracts and
Callgrind on native PRs. Accept the observed native latency gap for Phase 2
and retain the 5-minute median target and 3-minute stretch goal for future
measurements. The only final-head PR in the measured native cohort changed
CI. Measure subsequent C/C++ changes before treating its duration as the
typical contributor wait. [Placement issue](https://github.com/OpenTLV/opentlv/issues/227)

### Measurements after parallelization

The [baseline ledger](#run-ledger) identifies the original runs and revisions.
The table uses the [same timing method](#measurement-method), with the
new gate names `main-quality` for Main and `full-quality` for Full and
preview. Each cell gives sample size, elapsed p50 / p90 (minutes:seconds),
and **total** runner minutes. The post-classifier PR and Main cohorts end
with the merge of #240 on 2026-12-28. Only final submitted PR heads enter
the PR cohorts. Single-run percentiles describe that observation alone.

| Entry point | Before Phase 2 · n · p50 / p90 · runner min | After #226 · n · p50 / p90 · runner min | Median target |
| --- | --- | --- | --- |
| Prose eligible under #226 | 1 · 14:59 / 14:59 · 32.90 | 1 · 0:20 / 0:20 · 0.42 | 1:00 met in sample |
| Native PR | 3 · 14:18 / 14:48 · 100.75 | 1 · 9:28 / 9:28 · 25.80 | 5:00 missed by 4:28 |
| Push to Main | 6 · 12:24 / 16:21 · 182.28 | 2 · 2:15.5 / 2:16 · 4.73 | 20:00 met in sample |
| Manual Full | 1 · 13:03 / 13:03 · 38.97 | 1 · 7:07 / 7:07 · 34.92 | 40:00 met in sample |
| Weekly Full | 1 · 10:46 / 10:46 · 33.68 | 0 · — | 40:00 unmeasured |
| Release preview | 1 · 12:33 / 12:33 · 39.00 | 1 · 10:02 / 10:02 · 33.27 | 60:00 met in sample |
| Release publication | 1 · 14:25 / 14:25 · 37.12 | 0 · — | 60:00 unmeasured |

The prose comparison uses #232, whose complete diff qualifies under the
current classifier. The three documentation changes in the original audit
also touched the changelog and would take the native path today. The native
baseline covers product changes. For a closer workload comparison, #236
through #239 changed workflow or analysis tooling while keeping the library
sources and C/C++ test sources fixed. Their different job layouts are
shown individually below. Main compares the baseline merges with the two
merges running the final classifier revision and its documentation update.
Release preview stops after Full and has its own cohort.

#### Run ledger after the workflow split

All linked attempts are first attempts. Wait is creation to first job start.
Idle includes that initial wait and gaps between jobs. Runner minutes sum
executed job intervals, including parallel work. Independent managed CodeQL
runs and time awaiting human review are outside these numbers.

| Entry point | Revision | Run / attempt | Wait / idle (s) | Elapsed | Runner min |
| --- | --- | --- | ---: | ---: | ---: |
| Eligible prose baseline #232 | `088d1960` | [50755897473/1](https://github.com/OpenTLV/opentlv/actions/runs/50755897473/attempts/1) | 3 / 5 | 14:59 | 32.90 |
| Native #236, before parallelization | `626c6aaa` | [50803012295/1](https://github.com/OpenTLV/opentlv/actions/runs/50803012295/attempts/1) | 2 / 4 | 15:16 | 34.63 |
| Manual Full, merge of #236 | `d2d21858` | [50807439653/1](https://github.com/OpenTLV/opentlv/actions/runs/50807439653/attempts/1) | 4 / 10 | 11:23 | 38.25 |
| Release preview, merge of #236 | `d2d21858` | [50807730199/1](https://github.com/OpenTLV/opentlv/actions/runs/50807730199/attempts/1) | 4 / 13 | 13:36 | 40.92 |
| Native #237, parallel analysis | `818365b5` | [52279845608/1](https://github.com/OpenTLV/opentlv/actions/runs/52279845608/attempts/1) | 25 / 27 | 12:51 | 23.40 |
| Native #238, parallel Linux | `1334df51` | [52288986562/1](https://github.com/OpenTLV/opentlv/actions/runs/52288986562/attempts/1) | 2 / 4 | 6:21 | 24.07 |
| Native #239, classifier enabled | `d1988e00` | [52291890019/1](https://github.com/OpenTLV/opentlv/actions/runs/52291890019/attempts/1) | 3 / 6 | 9:28 | 25.80 |
| Main, merge of #239 | `43e02d1c` | [52297285111/1](https://github.com/OpenTLV/opentlv/actions/runs/52297285111/attempts/1) | 3 / 5 | 2:16 | 2.38 |
| Prose #240, signed final head | `5cc71f3d` | [52299398839/1](https://github.com/OpenTLV/opentlv/actions/runs/52299398839/attempts/1) | 2 / 4 | 0:20 | 0.42 |
| Main, merge of #240 | `e4f03b57` | [52299953292/1](https://github.com/OpenTLV/opentlv/actions/runs/52299953292/attempts/1) | 3 / 6 | 2:15 | 2.35 |
| Manual Full, merge of #240 | `e4f03b57` | [52300425674/1](https://github.com/OpenTLV/opentlv/actions/runs/52300425674/attempts/1) | 6 / 13 | 7:07 | 34.92 |
| Release preview, merge of #240 | `e4f03b57` | [52300445663/1](https://github.com/OpenTLV/opentlv/actions/runs/52300445663/attempts/1) | 3 / 11 | 10:02 | 33.27 |

The four #239–240 PR runs had zero cancellations and zero retries.
Two earlier heads of #240 passed in [20s](https://github.com/OpenTLV/opentlv/actions/runs/52297960148/attempts/1)
and [26s](https://github.com/OpenTLV/opentlv/actions/runs/52298085701/attempts/1).
First submission to first green took 20s for #240 and 9m28s for #239.
During the rollout, [#237's superseded head](https://github.com/OpenTLV/opentlv/actions/runs/52278928343/attempts/1)
used 17.07 runner minutes. Its Linux job was cancelled and its aggregate
failed. The replacement head passed 18m50s after creation of the first run.

### Which jobs delayed the native result

On #239, the classifier finished at +0:08. Linux contracts and Memcheck
started at +0:10 and finished at +9:20. The Linux contract reports were
uploaded by +3:15. Valgrind installation took 18s and Memcheck, including
its negative controls, took 5m45s. Scheduling and executing the gate added
8s. The next latest worker was source analysis at +4:56. Keeping the same
job times and gate overhead, moving Memcheck alone would still give about
5:04. On #238, Memcheck took 3m09s and analysis finished at +5:23. These
two observations show why a single timing cannot establish the savings from
moving a check. [#239 steps](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/52291890019/attempts/1/jobs?per_page=100)
· [#238 steps](https://api.github.com/repos/OpenTLV/opentlv/actions/runs/52288986562/attempts/1/jobs?per_page=100)

Bounded fuzzing finished at +3:40 on #239, both Windows legs by +1:45 and
Callgrind at +1:13. All finished before analysis and Memcheck on #238 as
well. Removing these jobs would save runner minutes on both runs while
leaving the required result at the same time. Keeping Memcheck on the GCC
Debug build preserves pre-merge memory diagnostics without a second build
or binary transfer.

### Check ownership and failure policy

The [governance matrix](governance.md#continuous-integration) gives the
individual jobs, platforms and audit modes. Phase 2 defers no checks to Main.

| Earliest detection | Owner and evidence | Failure and recovery |
| --- | --- | --- |
| Proposed merge | PR runs native builds, GCC public headers, core contracts, sanitizers, Memcheck controls and reports, paired coverage, package and fuzz checks, allocation and performance baselines, Windows contracts and source/workflow analysis. The five-path prose allowlist selects classifier and workflow analysis, including documentation links. | The gate requires every expected result and the exact permitted skips. Fix the failing check and obtain a green result on the new head. The [#239 required check](https://github.com/OpenTLV/opentlv/actions/runs/52291890019/job/161722332826) and [protected branch rule](https://github.com/OpenTLV/opentlv/rules/27461544) both identify GitHub Actions app 15368 and `fixed-tlv-quality`. |
| Merged SHA | Main checks the actual static/shared package, installed and relocated consumers, symbols and online workflow audit. Both jobs must pass for `main-quality`. | Prioritize a red Main, fix or revert and record the failing revision and passing recovery run. Each push selects the complete pair on its own SHA, including a replacement after cancellation. |
| Manual or weekly Full | Full calls PR with `full: true`, including for a prose change. It adds Clang headers, repeated contract inventories, Windows packages, the paired Document performance comparison and verified source archive. `full-quality` checks 15 qualification legs and ten required input artifacts. | A missing leg, failed control, missing report or wrong-run archive blocks qualification. Correct the cause and collect complete evidence for the selected SHA. |
| Protected-main Release | Prepare binds version and SHA. Release calls Full in that dispatch with the version. Preview ends at its Full gate. Publication verifies, attests and uploads the source archive produced in the same run. | A failed Full blocks attestation and publication. Follow the [release recovery procedure](governance.md#release-automation) for an interrupted publication. |

The classifier, aggregate and Full inventory suites passed locally (3, 7
and 10 tests). They exercise native/prose selection, missing results,
failure, unexpected skip, cancellation, wrong profile, wrong SHA and
wrong-run artifacts. The Full inventory suite checks manual, weekly and
Release selection. The [native PR](https://github.com/OpenTLV/opentlv/actions/runs/52291890019)
also ran these suites. The [release handoff](#release-handoff) records the
hosted weekly trigger and the accepted release rehearsal.

Manual Full and protected-main Release preview each built the source archive
at `e4f03b571ff144445f40e39fc63c82c3b085b6cc`. Downloading each run's
`fixed-tlv-source` and running `scripts/release_assets.py verify` confirmed
the embedded commit, the 0.2.0 version prefix and the archive checksum.
Both tarballs had SHA-256
`4fd373225e3aa7c6884cade4b9bcaec6fa0f2879c32e327847a6564d1ad758de`.
The preview used `publish=false` and the version from the first dated
changelog section. [Manual source artifact](https://github.com/OpenTLV/opentlv/actions/runs/52300425674/artifacts/18051103553)
· [Release preview source artifact](https://github.com/OpenTLV/opentlv/actions/runs/52300445663/artifacts/18052471537)

Both Full gates passed on attempt 1 with all 15 qualification legs and
ten required artifacts. The preview skipped only `attest` and `publish`.
The evidence manifests identify each job, preset and selected artifact.
[Manual Full evidence](https://github.com/OpenTLV/opentlv/actions/runs/52300425674/artifacts/18052837059)
· [Release preview evidence](https://github.com/OpenTLV/opentlv/actions/runs/52300445663/artifacts/18053725218)

## Release handoff

The six successful GitHub runs below cover the CI entry points for
[#230](https://github.com/OpenTLV/opentlv/issues/230). Each link selects
attempt 1. PR revisions identify the submitted head. Actions tested its
proposed merge. Main, Full and Release used the listed revision directly.
The active entry points are [PR](../.github/workflows/pr.yml),
[Main](../.github/workflows/main.yml), [Full](../.github/workflows/full.yml)
and [Release](../.github/workflows/release.yml). Release calls the
[publication workflow](../.github/workflows/publish.yml) after attestation.

| Event and revision | Selected configuration and observed result | Retained evidence |
| --- | --- | --- |
| [Native PR #239](https://github.com/OpenTLV/opentlv/actions/runs/52291890019/attempts/1) · `d1988e00` | Linux contracts, sanitizer, coverage, package, fuzz, resource and performance checks, source and workflow analysis, Win32 and x64 contracts passed. Only Windows packaging skipped. | [Required check](https://github.com/OpenTLV/opentlv/actions/runs/52291890019/job/161722332826), Linux CTest artifact `18047798191`, Memcheck `18050095274`. |
| [Prose PR #240](https://github.com/OpenTLV/opentlv/actions/runs/52299398839/attempts/1) · `5cc71f3d` | Classifier, offline workflow analysis with link checks, and required gate passed. All native workers and Windows packaging skipped as selected. | [Gate](https://github.com/OpenTLV/opentlv/actions/runs/52299398839/job/161742337333). This profile produces no artifacts. |
| [Main push after #243](https://github.com/OpenTLV/opentlv/actions/runs/52354317238/attempts/1) · `4843b77c` | All three jobs passed, including online workflow analysis and extracted static/shared package consumers. | [Package log](https://github.com/OpenTLV/opentlv/actions/runs/52354317238/job/161929700308), [Main gate](https://github.com/OpenTLV/opentlv/actions/runs/52354317238/job/161930805775). Both use job logs. |
| [Manual Full](https://github.com/OpenTLV/opentlv/actions/runs/52300425674/attempts/1) · `e4f03b57` | All 15 qualification legs passed, including Clang headers, repeat contracts and both Windows package architectures. Offline workflow audit. | [Manifest](https://github.com/OpenTLV/opentlv/actions/runs/52300425674/artifacts/18052837059) and [source](https://github.com/OpenTLV/opentlv/actions/runs/52300425674/artifacts/18051103553). |
| [Weekly Full](https://github.com/OpenTLV/opentlv/actions/runs/52345458615/attempts/1) · `5ecb0d65` | GitHub reported `schedule` on `refs/heads/main`. All 15 qualification legs passed with the online audit. | [Manifest](https://github.com/OpenTLV/opentlv/actions/runs/52345458615/artifacts/18072685315) and [source](https://github.com/OpenTLV/opentlv/actions/runs/52345458615/artifacts/18071247355). |
| [Release preview](https://github.com/OpenTLV/opentlv/actions/runs/52300445663/attempts/1) · `e4f03b57` | Protected-main dispatch passed preparation and its own Full with online audit. Both `attest` and `publish` were skipped. The preview performed no publication. | [Manifest](https://github.com/OpenTLV/opentlv/actions/runs/52300445663/artifacts/18053725218) and [source](https://github.com/OpenTLV/opentlv/actions/runs/52300445663/artifacts/18052471537). |

The weekly manifest records all ten input artifacts on
`5ecb0d652431557b2fb02e2ae433ca896d5b3a25`. Verification of the downloaded
source against that commit and its `SHA256SUMS` returned archive digest
`dd260c191a495fcafa8e2012bbf7d783a99343fc405206f0c5bee8223f0103bb`.
For the merged #243 revision, independent [managed CodeQL](https://github.com/OpenTLV/opentlv/actions/runs/52354315478/attempts/1)
passed C/C++, Actions and Python. The [effective branch rules](https://api.github.com/repos/OpenTLV/opentlv/rules/branches/main)
require an up-to-date branch and `fixed-tlv-quality` from GitHub Actions
(integration `15368`). See the [complete job inventory](governance.md#continuous-integration).

### Final CI timings through the merge of #243

The [measurement method](#measurement-method) uses elapsed time to the
gate and sums executed job durations for runner minutes. PRs cover the
five final heads of #239 through #243, grouped by the classifier's actual
selection. Main covers their five merge commits. Each passed on attempt 1.
The Full and preview rows use the runs in the handoff above.

| Cohort | n | p50 | p90 | Total runner minutes |
| --- | ---: | ---: | ---: | ---: |
| Native PR | 3 | 6:59 | 9:28 | 71.67 |
| Prose PR | 2 | 0:22.5 | 0:25 | 0.83 |
| Main push | 5 | 1:58 | 2:16 | 10.53 |
| Manual Full | 1 | 7:07 | 7:07 | 34.92 |
| Weekly Full | 1 | 9:23 | 9:23 | 34.62 |
| Release preview | 1 | 10:02 | 10:02 | 33.27 |
| Production publication with draft staging | 0 | — | — | — |

The native PR median exceeds the five-minute target by 1m59s. All three
native heads changed release or CI tooling. The [placement decision](#phase-2-placement-decision)
retains pre-merge coverage. The [run ledger](#run-ledger-after-the-workflow-split)
contains the first two PR/Main pairs. The additional pairs are
[#241 PR](https://github.com/OpenTLV/opentlv/actions/runs/52302411938/attempts/1) and [Main](https://github.com/OpenTLV/opentlv/actions/runs/52304958472/attempts/1),
[#242 PR](https://github.com/OpenTLV/opentlv/actions/runs/52312762647/attempts/1) and [Main](https://github.com/OpenTLV/opentlv/actions/runs/52351991023/attempts/1),
and [#243 PR](https://github.com/OpenTLV/opentlv/actions/runs/52353035029/attempts/1) and [Main](https://github.com/OpenTLV/opentlv/actions/runs/52354317238/attempts/1).

### Failure triage and local reproduction

The gate and Full inventory tests exercise success, failure, cancellation,
missing jobs or artifacts and unexpected skips. The hosted analyzer runs
these controlled inputs. A real [cancelled native PR](https://github.com/OpenTLV/opentlv/actions/runs/52278928343/attempts/1)
also recorded a cancelled Linux worker and a failed required gate. Missing
results and unexpected skips were exercised as fixtures. Main runs the
healthy relocated consumers on GitHub. Prioritize a failing Main package
job, fix or revert on the protected branch, and record the passing recovery
run on the merged SHA.

From a clean checkout, run the gate fixtures and the following Linux
relocation control. The control installs to a temporary prefix, relocates
it, runs the C99 consumers, then withholds the imported Core archive and
checks the diagnostic from a fresh consumer configuration.

```bash
set -eu
python3 -B -m unittest discover -s tests -p test_check_ci_gate.py
python3 -B -m unittest discover -s tests -p test_check_full_run.py
work=$(mktemp -d)
cmake -S . -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_LIBDIR=lib
cmake --build "$work/build" --parallel 2
cmake --install "$work/build" --prefix "$work/install"
mv "$work/install" "$work/relocated"
consumer() {
  cmake -S tests/package -B "$1" -DCONSUMER_LANGUAGE=C -DCMAKE_BUILD_TYPE=Release \
    -DEXPECTED_LIBRARY_TYPE=STATIC_LIBRARY -DPACKAGE_PREFIX="$work/relocated"
}
consumer "$work/healthy"
cmake --build "$work/healthy" --parallel 2
ctest --test-dir "$work/healthy" --output-on-failure --no-tests=error
mv "$work/relocated/lib/libopentlv_core.a" "$work/withheld.a"
if consumer "$work/broken" >"$work/broken.log" 2>&1; then exit 1; fi
grep -F 'libopentlv_core.a' "$work/broken.log"
mv "$work/withheld.a" "$work/relocated/lib/libopentlv_core.a"
consumer "$work/restored"
```

On `4843b77c`, a clean Linux checkout with GCC 15.2 passed all 7 gate tests,
10 Full inventory tests and 7 relocated C99 consumer cases. With Core withheld,
CMake rejected the relocated package and named the missing library.
Restoring the archive allowed a fresh configuration to succeed. The broken
relocation was exercised locally.

### Next planned production release

The [accepted rehearsal and effective release settings](governance.md#immutable-release-rollout)
close #229. The release owner will record the live draft-to-publication
sequence, immutable release ID, verified assets, provenance and timing at
the next planned production release in [#230](https://github.com/OpenTLV/opentlv/issues/230).
Production publication timing and the live immutable-release result remain open.

For v0.3.0, [#212](https://github.com/OpenTLV/opentlv/issues/212) owns
acceptance on the reviewed, versioned candidate. If it uses the revised
workflow, attach the same-SHA Full and protected-main Release preview
attempts, presets, job and artifact IDs, archive digest and embedded commit,
independent CodeQL results, released-binary checks and reviewed performance
deltas to the [candidate verification record](release-verification-v0.3.0.md#hosted-evidence-and-release-blockers).
Use the [Full evidence procedure](quality.md#full-ci-and-release-evidence)
to retain the artifacts. A weekly Full may qualify the same commit, and the
Release dispatch still collects its own Full evidence. An unaffected approved
candidate workflow follows its existing acceptance procedure.

## Maintenance baseline

Count checked-in workflow definitions once, before matrix expansion. Two files declare 12 jobs and 76 step entries. Fixed TLV has eight jobs and 58 steps (20 Linux, 4 resource, 11 Callgrind, 6 Windows contracts, 3 Windows package, 3 source analysis, 9 workflow analysis and 2 gate). Release has four jobs and 18 steps (6 prepare, 0 in the reusable call, 4 attest and 8 publish). A successful PR or push executes nine runner jobs including the gate, standalone Full eleven, preview twelve and publication fourteen.

For a repeatable script count, count unique repository-owned shell/Python files named directly in either YAML, including test modules named by unittest discovery. There are **22**: one package-install shell helper, fourteen Python entry points with explicit paths, and seven named unittest modules. Transitive imports, executable binaries, external actions, the pinned organization release tools, inline commands and the two hashed dependency lists are outside this count. Repeat these counts alongside latency after the split.

At `e4f03b57`, six workflow files declare 24 jobs and 90 step entries.
They directly name 26 scripts and test modules by the same counting rule.
PR declares 12 jobs and 46 steps. Main declares 3 and 5, Full 3 and 5,
Release 4 and 18, Windows profile 1 and 6, and workflow analyzers 1 and 10.
Reusable calls share one Windows profile and one analyzer definition.
After matrix expansion a successful native PR executes 13 runner jobs,
prose and Main each execute three, manual or weekly Full 17, preview 18,
and publication 20.
