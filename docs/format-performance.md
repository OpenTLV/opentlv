# Fixed TLV generic Core prototype

**The performance baseline is the optimized Core at `92c3fed`.** Compared
with the reference used to evaluate the prototype (`3c5a4b1`), the static
Core archive grew by 7,902 bytes and the shared Core library by 4,704 bytes.
All 56 released flat workloads matched that reference in two instruction
count runs.

## Core footprint and dispatch

The Fixed decoder fills a single diagnostic for a truncated tag, length or
value. The dispatcher checks the declared capabilities against the callbacks
present and validates the three diagnostic presence flags together.
Using the reference Ubuntu 24.04 x86-64 build with GCC 13.3.0 produced
these measurements.

| Metric | Initial prototype | Baseline `92c3fed` |
| --- | ---: | ---: |
| Static Core file, bytes | 19,266 | 18,866 |
| Shared Core file, bytes | 20,928 | 20,928 |
| Static Core `.text`, bytes | 5,584 | 5,408 |
| Shared Core `.text`, bytes | 5,814 | 5,638 |
| Generic Fixed decode, instructions per call | 215 | 209 |
| Generic Fixed measure, instructions per call | 124 | 124 |
| Generic Fixed encode, instructions per call | 348 | 348 |

The static archive still contains an additional 40-byte `.data.rel.ro.local`
section and an 8-byte `.rodata.cst8` section. The shared library still has
an additional 40-byte `.data.rel.ro` section. The pinned comparator requires
matching section sets. GCC Debug passed 437 of 437 CTest cases and covered
all 239 lines and 256 branch outcomes in `src/core/format.c`.

Restricting unmeasured BEGIN to Fixed TLV reduced the static Core archive
to 18,834 bytes. The shared library measured 20,928 bytes. Compared with
`92c3fed`, the `.text` section shrank by 16 bytes in each build. All 190
file and section measurements met the baseline limits, and all 56 released
flat workloads matched the baseline instruction counts in two Callgrind runs.

## Initial prototype measurements

The remaining measurements describe the snapshot identified in the
[measurement record](../benchmarks/evidence/format-core-linux-x86_64.json).

The [repository collector](performance-baseline.md#reproduce-a-comparison)
built `3c5a4b1`, v0.2.0 and a clean local snapshot of the prototype on one
Ubuntu 24.04 x86-64 userspace under WSL2. All three used GCC/G++ 13.3.0,
Valgrind 3.22.0, GNU size 2.42 and Google Benchmark 1.9.4. The collector
used its normal flags, workload catalog and three repetitions of 8,192
iterations. All 3,584 timing workloads supplied valid samples in each build.
Each of the two instruction runs per revision produced identical totals.

| Release artifact | `3c5a4b1` and v0.2.0 bytes | Prototype bytes | Delta |
| --- | ---: | ---: | ---: |
| Static Core | 10,964 | 19,266 | +8,302 |
| Shared Core | 16,224 | 20,928 | +4,704 |
| Static / shared IO | 15,084 / 21,072 | 15,084 / 21,072 | 0 |
| Statically linked C99 / C++17 writer | 16,888 / 17,088 | 16,888 / 17,088 | 0 |
| Dynamically linked C99 / C++17 writer | 16,208 / 16,456 | 16,208 / 16,456 | 0 |

The comparator returned `invalid` for both comparisons because the set of
sections changed. The new shared Core section `.data.rel.ro` occupies 40
bytes. The static Core sections `.data.rel.ro.local` and `.rodata.cst8`
occupy 40 and 32 bytes respectively. Core also adds six public functions,
the Fixed operation table and the checked dispatch code. Static Core
`.text` grew by 4,135 bytes and shared Core `.text` by 4,144. Each static
writer gained 48 bytes of `.text` and 76 bytes of `.rodata`, even though
its file size stayed the same. The zero-byte allowance applies to sections
as well as files. The [pinned revision](../benchmarks/performance-baseline.txt)
continues to govern the gate.

## Dispatch and allocation

The [C99 probe](../benchmarks/format_callgrind.c) compares the released entry
points and generic Core on the same seven-byte element, with a two-byte raw
identifier and a two-byte big-endian length. Construction and result checks
are outside each collection window. The generic decoder also produces the
framing intervals and raw length view. The following counts are instructions
per successful call, including the probe boundary. Two runs agreed exactly.

| Operation | Released Fixed | Generic Fixed | Delta |
| --- | ---: | ---: | ---: |
| Decode | 122 | 215 | +93 |
| Measure | 65 | 124 | +59 |
| Encode | 191 | 348 | +157 |

The release-path comparison and this opt-in probe answer different questions.
The package still exposes the specialized entry points. The generic caller
pays for capability dispatch, checked callback results and publication of
the richer framing or measurement. These single-element observations do
not establish a throughput threshold.

The GDB allocation observer exercised generic Fixed construction, decode,
measurement and encoding under static and shared linkage. Both builds passed
the allocator controls and observed zero heap calls in the measured windows.
The same runs covered 3,584 flat workloads, 30 structural workloads, ten
structural failures and 101 Document checks.

The [paired Document and structural harness](document-performance.md) collected
102 timing workloads. All 13 instruction profiles, 325 allocator and storage
counters, and 34 Document footprint metrics agreed with v0.2.0. The Document
archive measured 25,420 bytes and the shared library 30,216 bytes.
The released cursor and frame layouts still pass their ABI probes.

## Contract validation

GCC 13.3 Debug on Linux x86-64 and MSVC 19.52 Release on Windows x64 each
passed 437 CTest cases. Win32 Release passed 440, including logical sizes
above the native limit. Two fresh GCC coverage builds produced identical
reports with all 1,650 production lines, all 1,272 reachable branch outcomes
and all 60 public C functions covered. The static and shared Linux package
audits verified 17 Core, 18 IO and 25 Document exports, header isolation,
and installed C99 and C++17 consumers.

## Reproduction and review

Run the [pinned comparison](performance-baseline.md#reproduce-a-comparison)
on the candidate, then repeat with v0.2.0 as the reference. The measurement
record identifies both reference revisions and the local snapshot. Its
production digest covers `CMakeLists.txt` and all files under `include/`
and `src/`. In sorted path order, hash each UTF-8 repository-relative path,
a NUL byte and the binary SHA-256 of that file with LF line endings, into
one SHA-256 digest.

To repeat the dispatch observation, use the candidate collector's Callgrind
build. Set `profile` to that build's absolute path and run these commands
from a fresh output directory. Each client-request dump names the operation
and reports its count on the `totals:` line.

```sh
cmake --build "$profile" --target opentlv_format_callgrind
LD_BIND_NOW=1 valgrind --command-line-only=yes --tool=callgrind \
  --collect-atstart=no --cache-sim=no --branch-sim=no \
  --callgrind-out-file=callgrind.out "$profile/benchmarks/opentlv_format_callgrind"
```
