# Wire-format fuzz tests

From the repository root, build the standalone test project with Clang 18,
Clang++, compiler-rt (libFuzzer, ASan and UBSan), CMake, Ninja and Python 3.
The production C sources and all six harnesses receive sanitizer and coverage
instrumentation. Only the fuzz executables link the libFuzzer driver. The
flat reader and writer harnesses are C99. The Tree Reader and Tree Writer
harnesses are C++17, so that they can use the integration tests'
[reference model](../integration/structure_model.hpp).

```sh
CC=clang-18 CXX=clang++-18 cmake -S tests/fuzz -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-fuzz
python3 tests/fuzz/run.py build-fuzz fuzz-failures
```

The runner first replays each checked-in seed. It then gives each target a
fresh writable corpus, a fixed random seed of 31 and a 30-second mutation
budget. Inputs are limited to 1,024 bytes, each invocation has a five-second
timeout, and the process RSS limit is 512 MiB. The harnesses also enforce
the input bound when a file is supplied directly. The six mutation budgets
add up to three minutes.

## Seed corpus

Files in each `corpus/` subdirectory are raw bytes. The examples are literal
test vectors independent of the production encoder.

`fuzz_ber` takes the wire bytes directly. Seeds cover the Unbind envelope,
private tag 128, a long-form length and a child crossing the parent boundary.
It checks exact flat re-encoding of each complete root, then relays accepted
structural events with measured BEGIN and an eight-frame depth bound.

| Target | Input layout | Checked-in examples |
| --- | --- | --- |
| Reader | Tag width, length width, order selector modulo 3 (big, little, unknown), then wire bytes. Zero tag width and length widths outside 1–8 exercise format rejection. | `big-stream` contains adjacent records, `little-two` uses a two-byte little-endian length, `partial-value` ends inside a value, `empty-stream` has no record, and `invalid-width` has a zero-length field width. |
| Writer | Two width selectors (1 + byte modulo 8), a format selector, a capacity selector, tag bytes, then the value. | `exact`, `short`, `spare`, and `empty` cover an exact write, a failed append, unused capacity, and a zero-length value with an eight-byte length field. `large-spare` appends a 256-byte value with 1,053 bytes available. |

For the writer, bit 0 of the format selector chooses big (0) or little (1)
endian. After the first record, the writer tries an invalid format. Values
0 through 3 in bits 1–2 select zero tag width, zero length width, length
width 9, or unknown byte order, respectively.
Capacity selector 0 gives an exact fit for the next record
and 1 gives one byte too few. Selectors 2 through 255 scale from zero to
all remaining space in the test buffer.

The reader compares cursor and one-shot results to an independent length
decoder, checks borrowed pointers and consumed bytes, and re-encodes every
complete record. On truncation or end it checks the cursor and output
sentinels. The writer appends after a committed empty record and checks
the entire destination against independently constructed bytes. It checks
that a rejected reinitialization preserves the writer and its buffer, and
that a one-shot write with the same invalid format preserves the byte count
and the buffer. It then appends using the original format and checks
the count on short writes, state preservation on errors, and decoding back
to the original tag and value on success.

## Structural targets

In both structural targets, the tag width is 1 + the first byte modulo 3,
and the length width is 1 + the second byte modulo 8. A tag is constructed when the high bit of its first
byte is set. When flag bit 1 is set, the classifier rejects a tag whose first
byte is `FF` with result code 2, which OpenTLV does not assign. Bit 0 of the
flags selects big (0) or little (1) endian lengths.

| Target | Input layout | Checked-in examples |
| --- | --- | --- |
| Tree Reader | Tag width, length width, flags, workspace capacity modulo 8, then wire bytes. | `documented` is the [structural contract](../../docs/structural-io.md#example) example, `deep` nests six containers, `two-byte-little` uses two-byte tags and lengths, and `empty-stream` has no element. `nesting`, `truncated-root`, `depth` and `rejected-tag` stop with each structural error. |
| Tree Writer | Tag width, length width, flags, workspace capacity modulo 8, output capacity selector, then operations. | `nested-exact`, `deep` and `wide-little` encode valid streams. `nested-short` runs out of output, `depth` out of frames, and `outer-overflow` exceeds a one-byte parent length. `unbalanced-end`, `open-finish`, `invalid-kind`, `kind-mismatch` and `rejected-tag` are invalid sequences or tags. |

The Tree Reader target compares each event, the terminal result and its
diagnostic with the reference reader. A failing call must leave the cursor,
workspace and event unchanged and must fail the same way when repeated. The
frame after the capacity must stay untouched. The C++17 reader must publish
the same events. A second pass skips each root container after its `BEGIN`
and must match the flat reader's records. When the input reads to the end,
writing its events into an exactly sized buffer must reproduce it.

Each Tree Writer operation is one byte. Bits 0–1 select `BEGIN`, `ELEMENT`,
`END` or the invalid kind 0. Bit 5 gives the tag the wrong classification,
and bit 6 adds one tag byte. Bits 3 and 4 together declare one payload byte
more than the length field allows. Tag bytes follow, and an
`ELEMENT` adds a payload size byte and the payload. Capacity selector 0 fits
every event that the reference writer accepts, 1 is one byte short, and 2
through 255 scale from zero to 2,048 bytes. Each result and diagnostic must
match the reference writer, or a short output at the first event that does
not fit. Failures must preserve the cursor, workspace and every output byte.
The committed bytes must match the model, apart from the unspecified lengths
of open elements, and bytes past the cursor must keep their guard value.
The C++17 writer must return the same results and bytes. A finished stream
must read back as the written events.

## Document target

`fuzz_document` checks the C99 builder and the C++17 Document facade with a
one-byte tag and one-byte length. The first five input bytes set the frame
capacity (modulo 9), Document depth limit (modulo 9), node limit (modulo 33),
encoded size limit (0–255 bytes) and builder controls. The remaining bytes
hold the wire input. The [import model](../integration/import_model.hpp)
predicts the parse result. Its classifier treats tags 20–2F (hex) as
constructed. The caller's allocator checks a 32 KiB live storage budget and
requires every operation that discards a tree to release its storage.

On successful parse, the harness checks the bytes of the forest and first
root. A truncated subtree insertion must preserve that root, the revision
and the forest. Erasing and reimporting the root before its surviving next
sibling must restore the input bytes. Short output and insufficient frames
for a selected constructed root must leave the buffer untouched. Retrying
with sufficient space must produce the expected bytes.

The C builder consumes the reference reader's events. Each node allocation
is refused once before retry. Finishing with a node open must fail, and a
completed builder must publish exactly once. Control bit 6 enables source
locations. Bit 7 cancels the builder before the event selected by the low
six bits modulo the event count, exercising cleanup of a partially built tree.

`nested-exact` has two constructed levels, four nodes and nine wire bytes.
Four seeds reduce one limit by one while keeping the same bytes. Other
seeds cover empty input with zero limits, a partial root after a complete
root, a child extending beyond its parent and cancellation with a node open.

## Replay and regressions

The runner saves libFuzzer failure inputs under `fuzz-failures/<target>`,
for example `fuzz-failures/tree_reader`. A failed CI run uploads available
inputs in the `fixed-tlv-fuzz-failures` artifact. To replay one case, pass the file to the
same executable built from the same revision and toolchain, for example:

```sh
build-fuzz/fuzz_reader tests/fuzz/corpus/reader/partial-value
build-fuzz/fuzz_document tests/fuzz/corpus/document/nested-exact
```

For a confirmed regression, fix or track the finding and keep the smallest
reviewed input that demonstrates the contract in the corresponding seed
directory. The next CI run replays it before mutation.
