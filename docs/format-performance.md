# Fixed TLV and generic Core performance

## BER writer baseline

The [performance baseline](../benchmarks/performance-baseline.txt) is
`a198b65`, which adds form-aware measurement, checked sizing and encoding
to Core. The [CI comparison](https://github.com/OpenTLV/opentlv/actions/runs/52508227870/job/162447107245)
measured the same Git tree against the BER reader baseline on Ubuntu 24.04 x86-64.
All 56 Fixed TLV instruction counts and 175 of 190 footprint measurements
matched. All 15 increases were in Core. The per-metric zero-growth rule
continues to apply at the writer baseline.

| Core Release artifact | Reader baseline (bytes) | Writer baseline (bytes) | Increase (bytes) |
| --- | ---: | ---: | ---: |
| Static archive | 25,356 | 27,502 | 2,146 |
| Static `.text` | 9,356 | 10,651 | 1,295 |
| Shared library | 25,264 | 25,456 | 192 |
| Shared `.text` | 9,590 | 10,886 | 1,296 |

The [BER writer measurements](ber-writing.md#copy-traversal-and-storage-measurements)
cover traversal, copies and storage for the added operations.

## BER reader baseline

The BER reader baseline was `b5f2067`. This revision adds the iterative scanner, workspace decode and
structural event entry points to Core. The [CI comparison](https://github.com/OpenTLV/opentlv/actions/runs/52502190946/job/162426754871)
measured the same Git tree against `5762912` on Ubuntu 24.04 x86-64.

| Core Release artifact | Previous baseline (bytes) | BER reader baseline (bytes) | Increase (bytes) |
| --- | ---: | ---: | ---: |
| Static archive | 19,106 | 25,356 | 6,250 |
| Static `.text` | 5,590 | 9,356 | 3,766 |
| Shared library | 21,000 | 25,264 | 4,264 |
| Shared `.text` | 5,814 | 9,590 | 3,776 |

All 56 Fixed TLV instruction counts matched. Of 190 footprint measurements,
171 matched and 19 increased, all in Core. The `fixed-tlv-performance`
artifact from that run records every delta, including export and unwind
sections. The [zero-growth rule](performance-baseline.md) applies to each
individual metric at the new baseline.

## Generic IO review

The ten generic cursor operations are defined in the installed C99 headers and
used by the C++17 wrappers. The [IO contract](structural-io.md#generic-format-cursors)
covers caller-owned frames, measured BEGIN, in-place Fixed finalization and
publication guarantees.

The [pinned comparison](performance-baseline.md) passed against `5762912`
on Ubuntu 24.04 x86-64 with GCC 13.3.0 and Valgrind 3.22.0. All **246
deterministic metrics matched**. These include the 56 flat instruction
counts, reproduced twice per revision, and 190 footprint measurements.
Both revisions produced 3,584 wall-time medians.

| Release artifact | Static bytes | Shared bytes |
| --- | ---: | ---: |
| Core library | 19,106 | 21,000 |
| IO library | 15,084 | 21,072 |

The [C99 package consumer](../tests/package/format_io.c) reads and writes a
nested Fixed element through both flat and structural generic cursors and
checks the encoded bytes. The table measures the **whole executable** with
the candidate libraries from the footprint build. It includes the cursor
operations instantiated by this consumer. Both executables passed.

| C99 consumer linkage | File bytes | `.text` bytes |
| --- | ---: | ---: |
| Static OpenTLV | 25,304 | 8,374 |
| Shared OpenTLV | 16,376 | 3,205 |

To repeat, compile `tests/package/format_io.c` with `gcc-13 -std=c99 -O2
-DNDEBUG -march=x86-64 -mtune=generic`, add `-Iinclude` and link with
`-lopentlv_io -lopentlv_core` from the chosen footprint build. Run the
executable with the matching libraries, then use `stat -c %s` and `size -A`.

| Validation | Result |
| --- | --- |
| GCC 13.3 x86-64, Debug | 450 CTest cases passed. Coverage reached all 1,938 production lines, 1,490 reachable branch outcomes and 70 public C functions. |
| MSVC Release | 450 x64 and 454 Win32 cases passed, including the native-size boundary on measured BEGIN. |
| Clang x86-64, Debug | All 450 cases passed under AddressSanitizer and UndefinedBehaviorSanitizer. |
| Linux packages and allocation | Static and shared C99 and C++17 consumers passed. Export inventories cover 17 Core, 18 IO and 25 Document symbols. Both GDB runs passed their allocation controls and observed zero heap calls in the measured windows. |

The production digest, computed as described under
[reproduction and review](#reproduction-and-review), is
`0e86cc7ce6e5c72e67daff399ef51f01272151a4fa75233cd203d264410ded34`.

## Shared preflight and checked dispatch

The reference collector compared `5762912` with the previous baseline, `92c3fed`.
All 56 released flat workloads reproduced their pinned instruction counts in
both Callgrind runs. Seven of the 246 deterministic metrics increased. Both
revisions supplied all 3,584 timing medians.

The separate dispatch probe used Ubuntu 24.04 x86-64, GCC 13.3.0 and
Valgrind 3.22.0. The same probe object was linked against the Core and IO
libraries from `e342590` and the candidate. Each count below was reproduced
twice. The Fixed probe uses the same seven-byte element for both APIs.
The custom probe uses a one-byte identifier, three payload bytes and a
one-byte trailer, with user-supplied measure and emit callbacks.

| Instructions per call | Before (`e342590`) | Candidate |
| --- | ---: | ---: |
| Generic Fixed decode | 209 | 144 |
| Generic Fixed measure | 124 | 65 |
| Generic Fixed encode | 348 | 237 |
| Custom measure | 112 | 111 |
| Custom encode | 289 | 258 |
| Released Fixed decode / measure / encode | 122 / 65 / 191 | 122 / 65 / 191 |

| Release artifact or section, bytes | Previous baseline (`92c3fed`) | Baseline (`5762912`) | Delta |
| --- | ---: | ---: | ---: |
| Static Core archive | 18,866 | 19,106 | +240 |
| Static Core `.text` | 5,408 | 5,590 | +182 |
| Static Core `.eh_frame` | 976 | 1,048 | +72 |
| Shared Core library | 20,928 | 21,000 | +72 |
| Shared Core `.text` | 5,638 | 5,814 | +176 |
| Shared Core `.eh_frame` | 948 | 1,020 | +72 |
| Shared Core `.eh_frame_hdr` | 204 | 220 | +16 |

The static Release `format.c.o` measured 7,296 bytes at `e342590` and
7,568 bytes in the candidate. The existing zero-growth rule applies to each
file and section individually. The measured `src/core/format.c` has the
LF-normalized SHA-256 `43965e4d39c311ae606513a7c8960984791d0da6b3cc1c719d033a70aa3d8dc6`.

The candidate passed 439 CTest cases in GCC Debug, GCC Release and Windows
x64 Release, and 442 in Win32 Release. GCC covered all 1,673 production
lines, 1,262 reachable branch outcomes and 60 public C functions. The static
and shared GDB allocation checks each passed their controls and observed
zero heap calls in the measured windows. Clang 18 passed all 439 cases with
AddressSanitizer and UndefinedBehaviorSanitizer enabled.

To reproduce the dispatch comparison, build the candidate's
`opentlv_format_callgrind` target in the collector's Callgrind build. Use
that target's link command to link its probe object once against each
revision's Callgrind-build IO and Core libraries. Run each executable
twice with the Valgrind options below, using fresh output directories for
each run. Omit arguments for the Fixed comparison and pass `--custom` for
the custom record.

## Baseline footprint and dispatch

Compared with the prototype reference (`3c5a4b1`), the static Core archive
at `92c3fed` grew by 7,902 bytes and the shared Core library by 4,704 bytes.
All 56 released flat workloads matched that reference in two instruction
count runs.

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
