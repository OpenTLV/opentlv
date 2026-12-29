# BER v0.4.0 validation baseline

These are expected results for reviewing the [contract](ber-v0.4.md)
before implementation. Hex pairs denote octets. `XX × n` repeats one
octet; offsets start at zero. Run field and structural operations
separately in C99 and C++17. Keep independent decoder observations
alongside the expected result for the operation it actually supports.

## Field vectors

| Identifier bytes | Expected field result |
| --- | --- |
| `04`, `44`, `84`, `C4`; set bit `20` in each | Class 0, 1, 2, 3 respectively, number 4. Clearing/setting bit 0x20 gives primitive/constructed. Class and kind survive numeric encode. |
| `00`, `20`; `40`, `80`, `C0` | First two malformed as bare identifiers. Last three are valid zero in their respective classes. |
| `9E`, `9F 1F`, `9F 7F`, `9F 81 00`, `9F FF 7F`, `9F 81 80 00` | Context-specific primitive numbers 30, 31, 127, 128, 16383, 16384. Numeric measure/encode reproduces each width and byte sequence. |
| `9F 81` + `FF × 8` + `7F` | Eleven raw octets. Numeric decode and encode give 18446744073709551615. |
| `9F 82` + `80 × 8` + `00` | Eleven raw octets. Raw read succeeds at default limits. Numeric extraction overflows (2^64). |
| `9F 81` + `80 × 9` + `00` | Twelve raw octets. Default width returns LIMIT. At width 12 raw read succeeds, numeric conversion overflows. |
| `9F 1C`, `9F 80 1F`; `9F 81` | First two malformed at TAG 0. Last truncated at TAG 0, available 2, unknown final width. With max tag width 2 the continuation proves LIMIT. |
| `9C 05` | Prefix read consumes one byte, bare numeric extraction rejects trailing bytes. |

| Definite length field | Count and shortest encoding |
| --- | --- |
| `00`, `81 00`, `82 00 00` | 0 → `00` |
| `7F`, `81 80`, `81 FF`, `82 01 00`, `82 FF FF`, `83 01 00 00` | 127, 128, 255, 256, 65535, 65536 respectively. Each is already shortest. |
| `FE` + `00 × 125` + `01` | Consume 127 octets, count 1 → `01`. |
| `88` + `FF × 8`; `89 01` + `00 × 8` | First gives `UINT64_MAX`; second overflows. Both are complete fields. |
| `80`, `FF`; `83 FF` | Malformed as standalone definite fields; last is truncated at LENGTH 0, required 4, available 2. |

## Structural, writer and Document vectors

| Wire or operation | Expected observation |
| --- | --- |
| `30 80 04 02 00 00 00 00 05 00` | First root prefix [0,2), value [2,6), trailer [6,8), extent 8. BEGIN at 0, ELEMENT at 2 with payload `00 00`, END for 0, ELEMENT at 8. Every split inside the first root resumes to the same observations. Split after offset 6 gives TRAILER 6, required 2, available 1. |
| `30 04 30 80 00 00`; `30 80 30 02 05 00 00 00` | Definite parent with empty indefinite child; indefinite parent with definite child. Structural read, skip, append and per-container writes agree on extents 6 and 8. |
| `04 80 00 00`, `00 00`, `30 02 00 00` | Respectively: malformed LENGTH 1, malformed TAG 0, and a successful definite flat read followed by malformed TAG 2 on traversal. |
| `30 80`; `30 80 00`; `30 80 00 01` | TRAILER at 2: truncated (2 required, 0 available), truncated (2, 1), malformed (no required count). |
| `30 03 30 80 00 00` | Traversing the inner trailer gives NESTING at TRAILER 4, required 2, available 1. The byte at 5 is outside the definite parent. |
| `30 03 04 02 AA` | Definite flat read succeeds. Tree next, skip or import finds NESTING at VALUE 4, required 2, available 1. |
| `30 80 04 81 01 AA 00 00` | Input content size 4, trailer size 2. With value limit 3, fail LIMIT. With limit 4, normalize to `30 80 04 01 AA 00 00`. Exact revision-zero source copy yields all eight input octets. |
| `30 80 30 80 00 00 00 00` | Max depth 1 (or one scan frame) fails on second open. Depth 2 and two frames suffice for structural iteration. Include zero frames for primitives and empty-root exhaustion. |
| Flat indefinite append with tag `30` and children `04 02 00 00` | Checked size 8, write `30 80 04 02 00 00 00 00`. In a 7-octet destination, report required 8 and preserve all sentinel bytes. Appending at position 2 in a 9-octet buffer reports ELEMENT 2, required 8, available 7. |
| Same append with children `00 00`, `30 02 00 00` or `04 81` and zero capacity | Reject malformed root EOC, nested misplaced EOC or truncated length, respectively, before short output. Position, frames and destination bytes survive each failure. |
| Tree BEGIN `30` indefinite, absent budget; BEGIN `30` definite, budget 2; END | Early inner END fails NESTING. Retry with primitive `05 00`, then two ENDs. Output `30 80 30 02 05 00 00 00`. Unknown-size definite BEGIN instead returns UNSUPPORTED before mutation. |
| Import `04 81 01 AA` | Home measure 3, encode `04 01 AA`. Flat extent and exact source copy are 4. Test single subtree and forest with adjacent `05 00`. |
| Definite `30` containing `04 7D` + 125 payload octets | Parent starts `30 7F`. Append one payload octet by replacing the leaf. Parent becomes `30 81 80`, leaf begins `04 7E`. Home forest size increases from 129 to 131, subtree size from 127 to 128. A failed edit leaves both sizes and revision intact. |

On both ILP32 and 64-bit builds, decode the standalone count
`85 01 00 00 00 00` as 4294967296. With default limits and no payload,
flat decode of `04` plus that field gives NATIVE_SIZE on 32-bit and
TRUNCATED at VALUE 7 on 64-bit. A logical measure of tag `04` with that
count gives extent 4294967303 on both. Measuring the same tag with
`UINT64_MAX` content gives OVERFLOW on both before any capacity check.
Exercise these paths with header-only input and logical measurement.

### Independent decoder observations

Expectations use [X.690 §§8.1.2–8.1.5](https://www.itu.int/rec/T-REC-X.690-202102-I/en).
OpenSSL 4.1.0 `asn1parse -inform DER -i` was run with the complete binary
encodings on standard input. The option selects binary input. To replay a
row, for example, run the following in a POSIX shell:

```sh
printf '%s' '30800402000000000500' | xxd -r -p | openssl asn1parse -inform DER -i
```

| Operation and cases | Observed result |
| --- | --- |
| Parse the six context-specific tag transitions, each followed by `00` | Reported 30 through 16384 as listed above. |
| Parse the six shortest length transitions on tag `04` with exactly that many zero payload octets | Reported counts 127, 128, 255, 256, 65535, 65536. |
| Parse the mixed trees in the first two structural rows | Reported the child payload `0000`, EOC at 6 and adjacent root at 8 in the first. Reported EOCs at 4 and 6 respectively for the other two. |
| Parse `04 81 01 AA` and the 126-count-octet padded length with tag `04` and payload `AA` | Reported one content byte at header widths 3 and 128. |
| Parse primitive indefinite or child-overrun vectors | Both returned a decoding error. |
| Parse `9F 1C 00`, `9F 80 1F 00`, top-level EOC, missing or malformed EOC | Parser accepted `9F 1C 00` as number 28 and `9F 80 1F 00` as 31. It also accepted `00 00`, `30 80 05 00` and `30 80 00 01 00`. These disagree with the target framing verdicts. |
| Parse the numeric maximum tag followed by zero length | Parser returned an error. This tool cannot establish agreement on the full numeric range. |

PR review should record reviewer, revision, disputed rows and disposition.
These parser observations cover decoding only. Record writer, retry,
Document and unsupported Probe/TestLab operations separately. Keep
[Corpus #40](https://github.com/OpenTLV/opentlv-corpus/issues/40) evidence
scoped to the bounded profile. See the [candidate verification report](release-verification-v0.4.0.md) for executable comparisons and measured results.

## Repeatable performance comparison

Use the [Fixed TLV collector, pinned toolchain and comparison commands](performance-baseline.md#reproduce-a-comparison)
for the existing regression budget. For BER, pin the released v0.3.0 tag
and the reviewed candidate commit, compiler and flags in the report. Compare
common definite workloads on both revisions. Establish the first candidate
measurements for expanded operations as a separate series.

| Workload | Deterministic fixture and measured operation |
| --- | --- |
| Flat and structural throughput | Repeat `04 03 00 01 02` for exactly 1, 64, 1024 and 16384 roots. Decode, check constructed children, measure and append in separate runs. Use shortest headers, then replace each length with `82 00 03` for the padded series. |
| Depth and resume | Wrap one `05 00` leaf in 1, 8, 32 and 128 `30` containers. Run all-definite, all-indefinite and alternating (outermost definite) forms. Set depth and frames to the fixture depth. Measure flat next, tree walk, validated skip and resumed scan with the input exposed whole, one byte at a time and 64 bytes at a time. |
| Write and edit | Build the same trees with measured BEGIN and with unknown-size indefinite BEGIN where supported. Exercise flat append from encoded children. Import and encode the forest and a subtree, then replace a 125-octet leaf with 126 octets as above. Exclude fixture generation from each measurement. |

Use Release builds, identical host and flags for each pair and separate C99
and C++17 drivers. Run x86 (`sizeof(size_t)==4`) and x86-64 (=8), with
matching 32-/64-bit libraries. Record architecture, OS, compiler, flags,
linkage, tool versions, revision, operation, fixture, depth, fragment size
and output digest. Verify event counts and bytes against the fixture before
timing. Report a gap for unavailable counters on a platform.

Collect Callgrind instructions twice and require identical counts. Collect
three repetitions of 8192 iterations for timing and report median ns/op and
bytes/s. In separate instrumented runs, count bytes examined again after
the first scan, payload bytes copied, allocations, high-water frame count
and workspace bytes. Record stack usage from compiler stack reports and
static/shared file and section sizes with the footprint tool. Report maxima
as well as per-operation totals. Check linear growth in encoded bytes for
structural traversal, bounded per-byte resume work, O(depth) frame storage,
zero subtree copies on END and zero Core/IO heap calls. Measure read-only
Document allocation windows separately from import and mutation. Review
regressions individually alongside the existing Fixed TLV gate. The [candidate report](release-verification-v0.4.0.md) records measured scope and limitations.
