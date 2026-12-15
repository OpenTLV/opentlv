# Structural IO

## Generic format cursors

Link `OpenTLV::io` and include `<opentlv/io/format_io.h>` or
`<opentlv/io/format_io.hpp>`. The installed headers define the generic cursor
operations. C99 callers compile the operations they use in each translation
unit. C++17 callers share inline definitions across translation units.
The flat reader requires decode, the flat writer
requires emit, and the tree cursors require structural read or measured BEGIN.
Initialization checks capabilities before publishing a cursor. Each cursor
copies the descriptor. Keep custom callbacks and their context alive and
immutable through the last use of every copy. A tree cursor also copies the
optional classifier and borrows its context. Supply a classifier for Fixed TLV.
When a format supplies an intrinsic kind, an additional classifier must agree.

A flat read returns the decoded element and its framing offsets relative to the
element start. The cursor advances by the complete extent. A tree reader
publishes BEGIN after validating the complete parent, including its trailer.
Only its value interval is available to children. END repeats the saved tag,
value, depth and start offset, and advances past the trailer. Skip moves to the
pending END. Input bytes must remain immutable through the last use of any view.
Format diagnostics retain their presence flags. A known offset is relative to
the original buffer. A truncated child of a complete parent reports nesting.

### Writing and retrying a measured container

Supply one exclusive `opentlv_read_frame_t` or `opentlv_write_frame_t` per open
container. With GCC 13.3 on x86-64, a generic read frame occupies 56 bytes,
a generic write frame 40 bytes and a Fixed structural frame 16 bytes.
Allocate using the frame type on the target platform. Depth zero accepts
primitive roots with no frames. Tree Writer uses the output buffer itself for the prefix, child bytes and trailer. A BEGIN tag
is borrowed only for the call. A primitive payload is copied once. Input views,
the spans being written, workspace and callback context must be disjoint.

Pass the exact sum of the children's **complete destination extents** to
`opentlv_format_tree_writer_write` as `value_size` on BEGIN. In C++17 use
`writer.write(begin_event, child_bytes)`. Measure each child with the
destination descriptor, including its prefix and trailer. A reader's observed
value length is a valid budget for an unchanged subtree under the same
size-preserving configuration. A decoder may accept a wider length field than
its encoder emits. In that case compute the destination budget from the leaves up.

BEGIN checks kind, depth, native size, parent budget and capacity for the entire
container before emitting its final prefix and trailer. The cursor then points
at the first child slot. An over-budget child or an underfilled END reports
invalid length. Retry with a fitting child or fill the remaining budget and
retry END. A short buffer reports the proposed element's offset, its complete
size and the space available. To use a larger buffer, initialize a new cursor
and replay the events. A null size on BEGIN requests in-place finalization and
requires the unmeasured-BEGIN capability. Pass a null size on ELEMENT and END.

At depth zero the bytes before the cursor position are committed roots. With a
root open, its first frame's `start` is the committed length. Bytes after that
point may include a reserved trailer beyond the cursor. Finish checks that all
containers have closed. A failed operation preserves the cursor, active frames
and committed bytes. All destination bytes are preserved on preflight failure.
An emitter that violates its post-measurement contract can modify its framing
spans before returning an error. IO detects a bad status or count and preserves
the cursor. See the [Core callback requirements](format-core.md#custom-operations).

The [C99 consumer](../tests/package/format_io.c) relays a measured Fixed
container. The [IO tests](../tests/io/format_io_test.cpp) exercise changing
prefix widths, normalizing output, trailing framing and retry boundaries.

## Fixed TLV cursors

A nested Fixed TLV stream uses the existing [wire layout](fixed-tlv.md). No
new wire format is involved. A constructed element is an ordinary element
whose value is a sequence of zero or more complete child elements in the
same format. Children have the same tag width, length width and byte order
as their parent. The length of a constructed element counts every byte of
its children, including their headers.

`<opentlv/core/structure.h>` declares the shared event types and
`opentlv_classifier_classify`. The [Tree Reader](#reading-nested-elements) uses them to
traverse nested elements, and the [Tree Writer](#writing-nested-elements)
encodes them into a caller-owned buffer. Their IO headers are
`<opentlv/io/reader/tree_reader.h>` and `<opentlv/io/writer/tree_writer.h>`.
The C umbrella header `<opentlv/tlv.h>` includes all three.

## Classifying tags

A Fixed TLV tag is opaque. No bit or reserved value on the wire marks a tag
as constructed. The caller decides by supplying an `opentlv_classifier_t`.
`classify` is a required callback, and `context` is passed to it unchanged.
The callback receives the complete tag in wire order and stores
`OPENTLV_KIND_PRIMITIVE` or `OPENTLV_KIND_CONSTRUCTED`.
The model depends only on the tag bytes, never on the encoding scheme
of a particular tag width.

```c
static opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    const int constructed = tag->size == 1 && (tag->data[0] == 0x20 || tag->data[0] == 0x21);
    *kind = constructed ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

const opentlv_classifier_t classifier = {classify, NULL};
```

A policy can also reject a tag by returning an error. The cursors classify
through `opentlv_classifier_classify(classifier, tag, kind)`, which applies these rules:

- `classifier`, its callback, `tag` and `kind` are required. `tag->data`
  can be null only for an empty tag. A missing argument returns
  `OPENTLV_ERR_NULL_ARG` without calling the policy.
- An error from the callback is returned unchanged, including a code that
  OpenTLV does not assign. `OPENTLV_END` becomes `OPENTLV_ERR_INVALID_ARG`, because
  that result marks the end of a reader's input.
- If the callback returns `OPENTLV_OK` without storing either kind, the result
  is `OPENTLV_ERR_INVALID_ARG`.
- On any failure, `*kind` keeps its previous value, even if the callback
  wrote to its own output first.

The callback must return the same kind for the same tag bytes for as long
as a cursor uses the classifier. It must not call the cursor that invoked
it. The tag descriptor and its bytes are readable only during the call.
The cursors classify each element once, before publishing or encoding it.
A failed step classifies again when the caller retries it.
Flat reads and writes never classify tags and gain no extra work.

## Structural events

Both cursors exchange `opentlv_event_t` records in depth-first wire order.

| `kind` | Meaning | `element` |
| --- | --- | --- |
| `OPENTLV_EVENT_KIND_BEGIN` | A constructed element opens. Its children follow. | The tag and the complete value, which spans all child bytes. |
| `OPENTLV_EVENT_KIND_ELEMENT` | A complete primitive element. | The tag and the opaque payload. |
| `OPENTLV_EVENT_KIND_END` | The innermost open constructed element closes. | The same tag and value as its `BEGIN`. |

`depth` counts the constructed elements that enclose the event's element.
Root elements have depth 0. A stream can hold any number of roots, including
none. `offset` locates the first tag byte relative to the start of the
reader's input. An `END` repeats the `depth`, `offset` and `element` of its
`BEGIN`. An empty constructed element produces a `BEGIN` immediately
followed by its `END`. Its value is empty and points just past its header.
Zero is not an event kind.

Every sequence published by the reader has these properties:

- Each `BEGIN` has exactly one later `END`, and the pairs nest.
- Each `BEGIN` or `ELEMENT` has a depth equal to the number of open
  `BEGIN` events. Its offset is the end of the previous element in wire order,
  or the end of the enclosing header for a first child.
- Input that reaches `OPENTLV_END` leaves no element open.
- A primitive payload stays opaque, even when its bytes look like elements.

With a classifier that returns `OPENTLV_KIND_PRIMITIVE` for every tag, the
reader publishes one depth-0 `ELEMENT` per element of the flat
[reader](fixed-tlv.md#reading-elements), with the same tag and value views.
Each offset equals the flat cursor's position before that element. The
terminal result and its diagnostic also match the flat reader.

The writer reads `kind` from every event. It reads the tag of a `BEGIN`
and the tag and value of an `ELEMENT`. It ignores `depth`, `offset`, the
value of a `BEGIN` and the element of an `END`. These are reader outputs:
the writer derives lengths and depth from the events it has already
accepted. Writing every event that the reader publishes, with the same
format and classifier, reproduces the input bytes exactly. Fixed TLV has
exactly one encoding for each element sequence.

### Example

The format uses a one-byte tag and a one-byte length. The classifier above
treats tags `20` and `21` as constructed. The input
`20 05 01 01 AA 21 00 02 00` holds two roots: element `20` contains
`01 = AA` and an empty element `21`, followed by the empty primitive `02`.

| Event | `kind` | `depth` | `offset` | Tag | Value |
| --- | --- | ---: | ---: | --- | --- |
| 1 | `BEGIN` | 0 | 0 | `20` | `01 01 AA 21 00` |
| 2 | `ELEMENT` | 1 | 2 | `01` | `AA` |
| 3 | `BEGIN` | 1 | 5 | `21` | Empty, at offset 7 |
| 4 | `END` | 1 | 5 | `21` | Empty, at offset 7 |
| 5 | `END` | 0 | 0 | `20` | `01 01 AA 21 00` |
| 6 | `ELEMENT` | 0 | 7 | `02` | Empty, at offset 9 |

The next read returns `OPENTLV_END`. The traversal needs two frames, because
event 3 opens a second element inside the first.

## Depth and workspace

Each cursor uses a caller-owned array of `opentlv_frame_t` and its capacity in
frames. Every open constructed element occupies one frame, so the capacity is
the depth limit. A `BEGIN` is valid at depths 0 through capacity − 1. A
primitive child of the deepest open element has a depth equal to the
capacity. A capacity of zero is valid: flat streams traverse normally and
the first constructed element fails. Neither cursor recurses or allocates.
Workspace size and the input or output buffer are the only limits on
traversal.

A frame records the offset of the open element's first tag byte. The reader
also records the offset just past its value. These two offsets are enough to
repeat the `BEGIN` at its `END` and to place the next sibling. The writer
patches the reserved length field at that recorded start when the element
closes. The cursor maintains the frame members. The caller must not read or
modify them while the cursor uses the workspace.

Store the workspace outside the input and output buffers, the cursor, and
the event and diagnostic outputs. A cursor borrows its workspace exclusively
from successful initialization until its last use or successful
reinitialization. Copies of a C cursor share the frames, so use only one
copy after copying. Two active cursors cannot share a workspace.

## Borrowed lifetimes

Reader events borrow the input in the same way as the flat reader. The tag
and value of each event point into the input and stay valid after the
cursor advances. Keep the input alive, unchanged and at the same address
while using the cursor or any published event.

The writer copies tag and payload bytes into the destination during each
call. The event and its bytes need only survive that call. They must be
disjoint from the bytes being written. A source can lie in a committed prefix
of the same buffer.

## Limits

Every element obeys the [flat size limits](fixed-tlv.md#checking-boundaries).
A constructed element's length counts its children and must fit the length
field.

- **Reader.** A `BEGIN` is published only when the whole value lies inside
  the input, or inside its parent's value. The reader never reads past the
  extent of a parent.
- **Writer.** A constructed element's final length is unknown until its
  `END`. The writer therefore rejects the event that would make the outermost
  open element's value too long for the length field. Every open element
  shares the same field width, and the outermost one has the longest value,
  so one check covers all of them. The rejected event returns
  `OPENTLV_ERR_INVALID_LENGTH` and changes nothing. Each open element can still
  close, and an `END` never fails because of its length.

Each header occupies at least two bytes, so the reader's input size and the
writer's output capacity bound the number of elements in a stream.

## Input and output policy

For v0.2.0, the reader requires the complete input in one bounded buffer,
as the flat reader does. It does not resume a stream across separate chunks.

- When a root extends past the end of the input, framing returns
  `OPENTLV_ERR_TRUNCATED` before publishing its `BEGIN` or `ELEMENT`.
  The diagnostic identifies the incomplete field, as in a flat read.
- A child that extends past its parent's value returns `OPENTLV_ERR_NESTING`,
  even when more input follows. No additional input can repair a complete
  parent that declares too few bytes.
- After framing detects an incomplete root, reinitialize the cursor with a buffer that
  holds more of the stream. Traversal then restarts at offset 0. A
  [Document builder](document-import.md#resuming-across-buffers) keeps the
  roots read before the truncated one.

The writer encodes into one bounded buffer. When a constructed element
opens, it writes the tag and reserves the length field. The reserved
bytes are unspecified until the matching `END` writes the length.
When no element is open, the committed prefix is a complete encoding.
Finalization succeeds only at depth 0. With an element still open, it returns
`OPENTLV_ERR_INVALID_ARG`.

## Failure behavior

Every result other than `OPENTLV_OK` preserves the cursor position, the workspace,
the event output and every destination byte. Repeating the call without
changing its inputs gives the same result.

A classifier can independently return any of the error codes below. The
reader and writer propagate that error with field `OPENTLV_DIAGNOSTIC_FIELD_NONE`,
even when the rejected tag lies inside a complete parent.

| Result | Reader checks | Writer checks |
| --- | --- | --- |
| `OPENTLV_END` | The input is exhausted with no element open. | Not returned. |
| `OPENTLV_ERR_TRUNCATED` | A root element extends past the input. | Not returned. |
| `OPENTLV_ERR_NESTING` | A child's tag, length field or value extends past its parent's value. | Not returned. |
| `OPENTLV_ERR_DEPTH` | A constructed element needs a frame beyond the capacity. | A `BEGIN` needs a frame beyond the capacity. |
| `OPENTLV_ERR_INVALID_ARG` | A cursor position beyond its bound, or a classifier that returns `OPENTLV_END` or no valid kind. | Same, and an unknown event kind, an `END` with no open element, a `BEGIN` whose tag is primitive, an `ELEMENT` whose tag is constructed, or finalization with an open element. |
| `OPENTLV_ERR_INVALID_TAG_SIZE` | Not returned for input. | The event's tag width differs from the format. |
| `OPENTLV_ERR_INVALID_LENGTH` | Not returned for input. | A payload exceeds its length field, or the outermost open value would exceed it. |
| `OPENTLV_ERR_BUFFER_TOO_SHORT` | Not returned. | The tag and reserved length of a `BEGIN`, or a complete `ELEMENT`, do not fit. |

Other argument, format and size errors follow the flat reader and writer.
The reader checks each element in this order: framing within its parent
or the input, then classification, then depth. The writer checks the
event kind and sequence first. It then checks the tag and, for an
`ELEMENT`, the value, in the order used by
[`opentlv_fixed_format_element_size`](fixed-tlv.md#checking-boundaries). Classification,
depth, the outermost length and capacity follow, in that order.

`OPENTLV_ERR_NESTING` belongs to `OPENTLV_RESULT_CATEGORY_MALFORMED_DATA`, and
`OPENTLV_ERR_DEPTH` belongs to `OPENTLV_RESULT_CATEGORY_CAPACITY`. Only structural
operations, and classifiers that choose them, return these codes. A
[Document](document.md#failure-precedence) also returns `OPENTLV_ERR_DEPTH` for
its depth limit.

When framing detects an incomplete field, the optional `opentlv_diagnostic_t`
identifies it as `OPENTLV_DIAGNOSTIC_FIELD_TAG`, `OPENTLV_DIAGNOSTIC_FIELD_LENGTH`
or `OPENTLV_DIAGNOSTIC_FIELD_VALUE`. The offset is relative to the start of the
input. The required count is the full field size. The available count ends at
the input or parent boundary. When a write exceeds the remaining capacity,
the field is `OPENTLV_DIAGNOSTIC_FIELD_ELEMENT` at the proposed write, with the
bytes that step needs and the capacity that remains. Whenever the field is
`OPENTLV_DIAGNOSTIC_FIELD_NONE`, the offset and both counts are zero.

In the [example](#example), the input `20 03 01 02 AA BB` returns a
`BEGIN` for `20`, then `OPENTLV_ERR_NESTING`. The child's value starts at
offset 4. It requires 2 bytes, but only 1 byte remains inside the parent.
`BB` lies outside the parent and is never borrowed. The input
`20 05 01 01 AA` returns `OPENTLV_ERR_TRUNCATED` before any event, at offset 2,
with 5 bytes required and 3 available.

## Reading nested elements

`opentlv_tree_reader_init` copies the format and classifier and borrows the
input and the workspace. The cursor starts at offset 0 with no element open.
Each call to `opentlv_tree_reader_next` publishes one event until the call
returns `OPENTLV_END` or an error. `opentlv_tree_reader_next_with_diagnostic` also
reports the [diagnostic](#failure-behavior) of each call.

```c
opentlv_frame_t frames[2];
opentlv_tree_reader_t reader;
opentlv_event_t event;
opentlv_result_t result = opentlv_tree_reader_init(&reader, input, input_size, &format, &classifier,
                                           frames, 2);
while (result == OPENTLV_OK && (result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK) {
    /* Handle event.kind at event.depth. */
}
/* OPENTLV_END means that every element was read and closed. */
```

The reader frames each element with `opentlv_element_read_with_diagnostic` inside the
innermost open value, or inside the input at depth 0. Then it classifies the
element and, for a constructed element, claims the next frame. It never
allocates or recurses. The flat `opentlv_reader_t` is unchanged and never
classifies tags.

Treat the cursor's fields as read-only. `pos` is the offset of the next
element, or the end of the innermost open value before its `END`. `depth`
counts the open elements. Initialization never reads the input, calls the
classifier or writes the workspace. A failed initialization leaves the
previous cursor unchanged. To restart after framing finds an incomplete root, pass
`&reader.format` and `&reader.classifier` to `opentlv_tree_reader_init` with a
buffer that holds more of the stream.

### Skipping an element

`opentlv_tree_reader_skip` moves the cursor to the end of the innermost open
element. The next call to `opentlv_tree_reader_next` publishes that element's
`END`. The skipped bytes are not framed or classified. A malformed child, a
child rejected by the classifier, or a child nested beyond the workspace
capacity is therefore not reported. The element's own extent was checked
before its `BEGIN`, so skipping never leaves its parent. To validate a
subtree, read its events instead. With no element open, the call returns
`OPENTLV_ERR_INVALID_ARG` and changes nothing.

In the [example](#example), calling `opentlv_tree_reader_skip` after event 1
moves the cursor to offset 7. The next events are event 5, the `END` of
`20`, and event 6.

## Writing nested elements

Construct an `opentlv_event_t` for each tag and payload, or pass events directly
from a Tree Reader that uses a separate workspace and input buffer. For
example, with the [classifier above](#classifying-tags), these three events
encode `20 03 01 01 AA` into an exactly sized buffer.

```c
const opentlv_fixed_format_t format = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
const uint8_t parent = 0x20, child = 0x01, payload = 0xAA;
const opentlv_event_t events[] = {
    {.kind = OPENTLV_EVENT_KIND_BEGIN, .element.tag = {&parent, 1}},
    {.kind = OPENTLV_EVENT_KIND_ELEMENT, .element = {{&child, 1}, {&payload, 1}}},
    {.kind = OPENTLV_EVENT_KIND_END}
};
uint8_t output[5];
opentlv_frame_t frames[1];
opentlv_tree_writer_t writer;
opentlv_result_t result = opentlv_tree_writer_init(&writer, output, sizeof output, &format,
                                           &classifier, frames, 1);
for (size_t i = 0; result == OPENTLV_OK && i < sizeof events / sizeof events[0]; ++i) {
    result = opentlv_tree_writer_write(&writer, &events[i]);
}
if (result == OPENTLV_OK) {
    result = opentlv_tree_writer_finish(&writer);
}
```

Initialization copies the format and classifier. Keep the output, workspace
and classifier context valid while writing. Treat the cursor fields as
read-only. `capacity` counts output bytes and `frame_capacity` counts frames.
A `BEGIN` reserves the header, an `ELEMENT` appends a complete primitive,
and an `END` fills the innermost reserved length in the format's byte order.
The children stay in place when the parent closes.

Check `opentlv_tree_writer_finish` before consuming `output[0..writer.pos)` as
a complete stream. It succeeds for an empty stream or after every container
has closed. If it returns `OPENTLV_ERR_INVALID_ARG` because a container is open,
write the missing `END` events and try again. A successful finish is
repeatable, and another root can be appended afterwards.

`opentlv_tree_writer_write_with_diagnostic` reports the output offset, bytes
required for the event, and bytes available on short output. In the example,
a four-byte buffer accepts `BEGIN` but rejects `ELEMENT` at offset 2 with
3 bytes required and 2 available. That call preserves the header, remaining
output bytes, cursor and workspace. To encode the same stream into a larger
buffer, reinitialize the writer there and replay the events.

## Compatibility

The [API and ABI baseline](api-abi.md#additions-for-v020) records the
structural headers, cursor layouts, result codes and exported functions.
C99 and C++17 callers can use these interfaces through `<opentlv/tlv.h>`.
C++17 callers can also use the typed `opentlv::tree_reader` and
`opentlv::tree_writer` through `<opentlv/tlv.hpp>`. See
[reading and writing nested elements](cpp-api.md#reading-and-writing-nested-elements).

## Verification

`CoreStructure` in [structure_test.cpp](../tests/core/structure_test.cpp)
checks `opentlv_classifier_classify`. `StructureModel` in
[structure_model_test.cpp](../tests/integration/structure_model_test.cpp)
checks the event model against the vectors above. Its
[reference reader and writer](../tests/integration/structure_model.hpp)
decode lengths independently of Core. They check balance and depth, how
the workspace bounds depth, nesting and truncation diagnostics, and
equivalence with the flat reader for all 16 wire layouts. They also check
the byte-exact round trip, invalid writer sequences, and outermost length
overflow. The Tree Reader and Tree Writer must reproduce these models'
events, results and bytes.

The [Tree Reader tests](../tests/io/tree_reader_test.cpp) check its
arguments, cursor bounds, unchanged state after each failure, diagnostics,
classifier calls, restarts and skipping. `TreeReaderModel` in
[tree_reader_test.cpp](../tests/integration/tree_reader_test.cpp) compares
its events, results and diagnostics with the reference reader. The inputs are
the vectors above at capacities 0 through 4, every prefix and single-byte
change of valid nested streams, and nested streams in all 16 layouts. It also
checks that every borrowed byte lies within the parent's value and that
the reader never writes beyond the workspace capacity.

The [Tree Writer tests](../tests/io/tree_writer_test.cpp) check exact and
short output buffers, invalid sequences, workspace depth and the largest
representable parent length. The
[integration tests](../tests/integration/tree_writer_test.cpp) replay
Tree Reader events against independent wire vectors and compare the writer
with the reference encoder across all 16 length layouts.

The [structural round-trip tests](../tests/integration/structural_round_trip_test.cpp)
check both cursors together. They read and write literal vectors with wider
tags and lengths, and 192 generated nested streams in all 16 layouts. Each
language's reader events are written by both the C and the C++17 writer. One
frame fewer, a length changed by one byte, or a cut header must fail as the
reference model fails. The flat reader must see each constructed value as its
children, and composing the streams with the flat writer must match the Tree
Writer. The tests also nest 1,000 containers without recursion and compare
child lengths of 2³² and 2⁶⁴ − 1 against their parent before narrowing them to
`size_t`. The [Tree Reader and Tree Writer fuzz targets](../tests/fuzz/README.md#structural-targets)
apply the reference model to mutated input under ASan and UBSan.

The [allocation probe](testing.md#heap-allocation-and-binary-size) shows
that the structural workloads and their failure paths make no heap
allocation in C99 or C++17. The [structural benchmark](testing.md#structural-io-workloads)
measures time per event at depths 1 to 64, beside flat reads and writes of
the same bytes. A traversal's only memory beyond the cursor is the workspace,
one `opentlv_frame_t` per level of nesting for the Fixed structural API.
The [performance comparison](format-performance.md#generic-io-review) records
the released flat operations' instruction counts and footprint alongside a
consumer that uses the generic cursors.
