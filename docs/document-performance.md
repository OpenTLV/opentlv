# Document and structural IO performance

## Generic Document measurements

The x86-64 build with GCC 15.2.0 uses a 168-byte document record and an
80-byte node record. Each node allocation adds its actual identifier and
primitive payload, plus 16 bytes when source recording is enabled. In the
four-node variable-format test, parse makes five allocator requests. Home
measurement reads a cached size. For an alternate destination the measurement
callback runs four times, once for each selected node. The same test parses
15 source bytes under a 13-byte home limit and emits 15 destination bytes.

For that tree, two constructed nodes are open at the deepest point. Home
encoding uses two 40-byte writer frames. Alternate-format encoding adds two
16-byte accumulator frames and two 8-byte saved sizes. Each thread supplies
its own arrays. The allocation probe exercises requirements, measurement and
alternate-format encoding inside its GDB allocation window and checks every
output byte. [Behavioral tests](../tests/document/format_test.cpp),
[allocation probe](../benchmarks/allocation_probe.cpp).

The following Fixed C99 workloads used the repository's
`opentlv_document_callgrind` driver on Linux x86-64 with GCC 15.2.0,
`-O2 -DNDEBUG -march=x86-64 -mtune=generic` and Valgrind 3.26.0.
Each count repeated exactly in two runs with `--collect-atstart=no`.
The static Document archive was 49,730 bytes in this build.

| Workload under `document/c99/v1/` | Instructions | Published reference below |
| --- | ---: | ---: |
| `parse/flat64` | 40,224 | 37,008 |
| `measure/chain4` | 156 | 153 |
| `encode/chain4` | 3,087 | 3,087 |
| `encode-selected/chain4` | 2,511 | 2,510 |

## Fixed Document reference

The comparison covers 72 C99 Document workloads and 30 C99/C++17 structural
IO workloads. The baseline is the commit that exports the Document CMake
target, `f6f761bb992ea5e3b307be778de66b046fd50278`. The candidate is
`bea907f99f66b8941ed6779d34031283d9c4f640`. Their production sources,
public headers and top-level CMake configuration are identical. This pair
establishes a reference for measuring future implementation changes.

All 13 profiled workloads had identical instruction counts in two runs per
revision and across revisions. All 72 Document allocator profiles matched.
The static archive was 25,660 bytes and the shared library was 30,280 bytes
on both revisions. Every reported section matched, including 11,808 bytes
of static `.text` and 12,040 bytes of shared `.text`. The
[complete comparison](../benchmarks/evidence/document-linux-x86_64.json)
records every timing median, deterministic metric, delta and harness fingerprint.

## Operation costs

A flat stream of 64 duplicate primitive roots occupies 448 wire bytes.
Parsing it makes 65 requests totalling 4,560 live bytes. Empty parse still
allocates a 144-byte document. Replacing the 64 roots makes 64 requests,
peaks at 4,629 bytes while the replacement and its predecessor coexist,
and ends at 4,560 bytes. An injected failure on the last replacement leaves
4,560 bytes with the live document. A failed parse releases all storage
before returning. Both paths release all blocks by destruction.

In a four-container chain, whole-document measure takes 153 instructions
in the source format. Encoding the first child and its descendants takes
2,510 instructions, compared with 3,087 for all roots. The document holds
477 bytes throughout these operations and makes zero allocator requests.
The selected handle and output workspace are prepared before measurement.
Across a chain of 64 containers and one primitive, source locations increase
parse storage from 4,437 to 5,477 bytes, or 16 bytes per node.

| C99 workload | Baseline ns | Candidate ns | Instructions on both |
| --- | ---: | ---: | ---: |
| `parse/flat0` | 186.6 | 119.8 | 539 |
| `parse/flat64` | 4,561.4 | 2,973.0 | 37,008 |
| `find/flat64` | 1,254.3 | 618.5 | 5,700 |
| `replace/flat64` | 6,735.4 | 3,334.7 | 32,930 |
| `measure/chain4` | 41.2 | 44.9 | 153 |
| `encode-selected/chain4` | 420.8 | 246.6 | 2,510 |
| `encode/chain4` | 755.3 | 281.6 | 3,087 |
| `flat-read/flat64` | 538.4 | 553.1 | 8,929 |
| `tree-read/flat64` | 922.7 | 928.9 | 15,294 |

Each wall time is the median of three repetitions of 8,192 iterations,
pinned to one logical CPU. Each instruction profile collects one call to the
prepared runner, including dispatch and allocator work within that call.
Setup, destruction and output validation occur outside the profile.
Across all 102 workloads, median times varied from -73.2% (`document/c99/v1/build/chain1`) to +158.6% (`document/c99/v1/builder/chain16`).
The shared host permits scheduling and clock-frequency variation even with CPU
affinity. Identical production inputs and matching instruction profiles provide
no basis for attributing these timing differences to a library change.

## Measurement boundaries

The host ran Ubuntu 26.04.1 x86-64 under WSL2 on an Intel Core i7-5820K.
Both revisions used GCC/G++ 15.2.0, Google Benchmark 1.9.4, Valgrind 3.26.0
and GNU size 2.46. Release C and C++ flags were
`-O2 -DNDEBUG -march=x86-64 -mtune=generic` with IPO disabled. Timing and
instruction counts use static linkage. Footprint covers the Document library
itself in both linkages. Core, IO and linked flat writers have their own
[reviewed baseline](performance-baseline.md).

Allocator counters measure requested bytes held by Document. The process
heap, allocator bookkeeping and caller-owned buffers sit outside that
measurement. The failure sample rejects the operation's final request.
The [contract suites](document-quality-v0.2.0.md) exercise failure at every
request. The GDB allocation probe checks structural and flat IO independently.
Static and shared runs each passed 3,584 flat workloads, 30 structural
workloads, 10 structural failure paths and 101 Document checks. The
[protected flat comparison](https://github.com/OpenTLV/opentlv/actions/runs/49170150458/job/151258811112)
passed on the candidate SHA with its pinned CI toolchain.

## Reproduce the comparison

Use Linux x86-64 with Git, Python 3.9 or newer, CMake 3.21 or newer, Ninja,
a C/C++ toolchain, GNU size, taskset and Valgrind with its development
headers. The recorded harness is available at commit
`0343b724495108ea82856b5387db47f184043611`. Use a checkout of that commit
to reproduce its fingerprints, or run the commands below from the current
checkout to repeat the comparison with the current preflight checks.
The driver builds that harness against each clean library checkout. For an
offline run, set `OPENTLV_GOOGLE_BENCHMARK_URL` to the absolute path of the
Google Benchmark 1.9.4 source archive. CMake verifies its pinned SHA-256.

```bash
set -eu
work=$(mktemp -d)
git worktree add --detach "$work/baseline" f6f761bb992ea5e3b307be778de66b046fd50278
git worktree add --detach "$work/candidate" bea907f99f66b8941ed6779d34031283d9c4f640
python3 -B benchmarks/measure_document.py "$work/baseline" "$work/candidate" "$work/results"
git worktree remove "$work/baseline"
git worktree remove "$work/candidate"
```

`results/comparison.json` gives baseline and candidate values and signed
deltas. Each revision directory retains the validated workload lists, raw
Google Benchmark samples, repeated Callgrind dumps, per-section size reports
and effective build settings. The driver requires matching build settings
and metric sets, complete timing repetitions and repeatable instruction
counts. Document and structural timing, instruction counts and footprint
are observations with no new regression budget.
