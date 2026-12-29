# BER-TLV v0.4.0 candidate verification

The v0.4.0 development sources implement the [BER framing contract](ber-v0.4.md).
The scan and writer measurements were taken at `3da0b19495d00ad730fd7e4eada1d2a63a5ecb34`.
The [one-shot comparison](#common-definite-read-compared-with-v030) measures the
direct definite reader alongside v0.3.0 and the unoptimized candidate.

## Independent structural observations

The [comparison](../tests/check_ber_reference.py) gives both programs the
same binary input. Its expected offsets, depths, header widths, content
lengths, forms and EOC positions are literals derived from
[X.690 (02/2021), ??8.1.2?8.1.5](https://www.itu.int/rec/T-REC-X.690-202102-I/en).
The [native observer](../tests/integration/ber_observe.c) walks all roots and
descendants through the public tree reader. OpenSSL 3.5.5 `asn1parse` uses
binary input. A partial observation followed by a parse error rejects the
sequence. The comparison covers framing and treats primitive data as opaque.

| Inputs | OpenTLV | OpenSSL | Observation |
| --- | --- | --- | --- |
| Three mixed trees | 3 agree | 3 agree | The zeros in the primitive at offset 2 remain content. The EOC at 6 closes its parent. The adjacent root begins at 8. Both nesting orders give the expected child offsets. |
| Two padded lengths | 2 agree | 2 agree | A one-octet value starts after a three-octet or 128-octet header. |
| Primitive indefinite length, child crossing its parent | 2 agree | 2 agree | Both structural walks reject. |
| Top-level EOC, missing EOC, malformed EOC | 3 agree | 3 disagree | OpenSSL accepts each input. OpenTLV rejects all three. |
| High form for tag 28, leading zero group | 2 agree | 2 disagree | OpenSSL accepts both encodings. OpenTLV rejects both. |
| Eleven-octet identifier for the maximum unsigned 64-bit tag | 1 agrees | Range limitation | OpenTLV consumes a 12-octet header. OpenSSL rejects the input. The [field tests](../tests/integration/ber_fields_test.cpp) check its numeric value separately. |

Replay from the repository root with a Linux test build:

```sh
cmake -S . -B build/ber-tests -G Ninja -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/ber-tests
python3 tests/check_ber_reference.py build/ber-tests/tests/opentlv_ber_observe
ctest --test-dir build/ber-tests --output-on-failure -R '^Ber'
```

OpenSSL supplies seven matching structural observations. Encoding, retry,
Document edits and exact source copying have no OpenSSL verdict. The
[writer tests](../tests/io/ber_write_test.cpp) compare constructed output with
literal wire bytes. The [Document tests](../tests/integration/ber_test.cpp)
compare normalized forest and subtree encodings with destination literals
and use retained input spans to inspect the original bytes. The C99
[flat example](../examples/ber.c) shortens a padded length and the C++17
[tree example](../examples/ber.cpp) writes an unknown-size indefinite
container with a measured definite child. Both run as package consumers.

[Corpus #40](https://github.com/OpenTLV/opentlv-corpus/issues/40) concerns
the bounded v0.3.0 profile. The inspected
[TestLab adapter configuration](https://github.com/OpenTLV/opentlv-testlab/blob/4df6e1d365b73666fea8c0e2f13b3bdcfe1b3a0e/pins.json)
pins the Fixed edition. Expanded BER has zero scored Probe operations here.

## Progressive prefixes and native stack

The [scan benchmark](../benchmarks/ber_scan.c) runs flat next, tree next
and validated skip with 1, 256 or 4096 primitive children. The trace build
uses depths 1, 8, 128 and 4096 and three layouts (definite, indefinite,
alternating). Each of the 324 rows checks the extent or final position and
tree event count. The table shows indefinite flat reads. Each entry counts
bytes loaded again from a previously observed wire address, including
repeated loads during one call. Workspace is the caller's frame array.

| Children | Depth | Wire bytes | Whole rereads | 64-byte rereads | One-byte rereads | Workspace bytes |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 256 | 1 | 516 | 1,026 | 1,026 | 1,283 | 88 |
| 4096 | 1 | 8,196 | 16,386 | 16,386 | 20,483 | 88 |
| 4096 | 128 | 8,704 | 16,767 | 16,767 | 21,118 | 11,264 |
| 4096 | 4096 | 24,576 | 28,671 | 28,671 | 40,958 | 360,448 |

The single-byte run on the largest input made 24,576 calls. It examined
24,576 distinct byte addresses. Retries repeat trailer lookahead and incomplete
field checks. Completed descendants stay behind the saved scan position.
At depth one, increasing the children sixteenfold increased rereads from
1,283 to 20,483. The observed growth on this series is linear. Validated
skip provisions separate traversal and scan arrays, up to 720,896 bytes.

On Linux x86-64, Clang 21.1.8 at `-O1`, the maximum sampled distance from
the driver to a Core wire-load callback was 584 bytes at **every tested
depth**. This measures the instrumented call path. The whole matrix also
completed with a 128 KiB process stack limit and identical counters.
The [4096-level regression](../tests/io/ber_stream_test.cpp) repeats a
depth failure with one missing frame and with a configured limit of 4095.
The cursor and published output survive both. Restarting with sufficient
workspace and extending a split final EOC completes the root.

The driver allocates fixtures and observation storage before traversal.
The counters cover scalar input loads in the compiled Core translation units.
The timing build and [timing series](ber-reading.md#scan-measurements)
omit the callbacks. To reproduce the instrumented matrix:

```sh
mkdir -p build/ber-trace
for f in src/core/*.c; do
  clang -std=c99 -O1 -fno-vectorize -fno-slp-vectorize \
    -fsanitize-coverage=func,trace-pc-guard,trace-loads -Iinclude -c "$f" \
    -o "build/ber-trace/$(basename "$f").o"
done
clang -std=c99 -O1 -DOPENTLV_BENCH_TRACE_LOADS -Iinclude -c benchmarks/ber_scan.c \
  -o build/ber-trace/driver.o
clang build/ber-trace/*.o -fsanitize-coverage=func,trace-pc-guard -o build/ber-trace/scan
(ulimit -s 128 && build/ber-trace/scan)
```

The [writer measurement](ber-writing.md#copy-traversal-and-storage-measurements)
on the candidate repeated 24 cases. At depth 128, tree writing copied its
4096-byte payload once, copied zero bytes on END and used 8192 caller frame
bytes. Checked flat append copied 4608 encoded child bytes once and used
11,176 frame bytes. Both emitted 4612 bytes. The GCC 15.2 Release BER library
file sizes on Linux x86-64 changed from 10,056 to 11,064 bytes static and
from 20,696 to 20,624 bytes shared with the direct definite reader. GNU
`size` reported 8453 text, 696 data and 8 BSS bytes in the updated shared ELF.
Core is a separate dependency. The [Fixed TLV gate](performance-baseline.md)
checks 56 instruction and 190 footprint metrics against the pinned budgets.

### Common definite read compared with v0.3.0

One-shot decoding of a definite element calls the descriptor's complete-element
decoder. It reads the same BER header as the tree reader, checks the declared
count against the logical, configured and native limits, and returns borrowed
spans. Indefinite content requires a workspace-backed scan to locate its EOC.

| Five-byte definite read | Callgrind instructions | Median CPU time (ns/call) |
| --- | ---: | ---: |
| v0.3.0 (`26ab8fd`) | 295 | 19.37 |
| v0.4.0 before optimization (`4fbcada`) | 426 | 34.41 |
| Direct definite read | 209 | 15.53 |

These measurements use the public C99 `opentlv_format_decode` on
`04 03 00 01 02`. Two Callgrind runs gave the same instruction count per build.
The nine timing samples per build each contain one million calls. The three
binaries ran in rotating order on one logical CPU after one warm-up round.
On this fixture the optimized operation used 29.2% fewer instructions than
v0.3.0. The comparison covers complete one-shot reads of this input.

All three static builds used Linux x86-64, GCC 15.2, C99, `-O2 -DNDEBUG`.
Initialize the descriptor once with the defaults for each version, then
call `opentlv_format_decode(&ber, wire, sizeof wire, &item, NULL)`. Verify
extent 5, a three-octet value and borrowed pointers to the tag and payload.
For instruction counts, warm up once and bracket a single call with the same
Callgrind collection macros as the [format probe](../benchmarks/format_callgrind.c).
Exclude initialization and output checks from the instruction window.

## Document edits and extension boundaries

The combined edit regression starts with padded source fields and a
127-byte normalized inner content. It replaces a leaf, crosses the length
boundary, inserts and removes a sibling, retries a size-limited form
change, then switches both containers again. After every operation it
checks forest bytes (including EOCs), subtree and forest sizes, revision
and the historical spans of both containers.

The [Core scanner](../src/core/scan.c) owns iterative traversal, parent
bounds and retry state. The [BER implementation](../src/core/ber.c)
recognizes identifier rules, length fields and EOC. IO dispatches header,
trailer and form-aware write operations. Document stores a form per node,
propagates sizes and compares descriptor settings when reusing cached sizes.
The [custom format initializer](../include/opentlv/core/format.h) supports
bounded-element operations. A future streaming provider would need a public
way to register stream callbacks and their context, specify resumable
header state and define when descriptor settings can share cached sizes.
The present stream context and cache comparison assume the three built-in
read limits. A different trailer or an additional form would also require
review of the form enum, writer reservation and Document form validation.

## Release gates

Local Debug contract runs passed 518/518 on Linux x86-64 (GCC 15.2) and
523/523 on Win32 (MSVC). Both exercise the standalone 64-bit length and
native-width overflow cases.

Run the PR contract, sanitizer, fuzz, Memcheck, allocation, package, API/ABI
and Fixed performance checks. The [Full workflow](../.github/workflows/full.yml)
accepts a pinned SHA. The [Release preview](../.github/workflows/release.yml)
requires protected `main`, a version selected in the dated changelog, the reviewed merge SHA
and `publish=false`. Record the resulting run links on
[issue #259](https://github.com/OpenTLV/opentlv/issues/259) before sign-off.
