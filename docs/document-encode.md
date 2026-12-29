# Document encoding contracts

Encoding turns an owned [Document](document.md), or one node and its
descendants, into a selected wire format. `opentlv_document_measure` stores the size of
the encoding. `opentlv_document_encode` writes it into a caller's buffer with
the [Tree Writer](structural-io.md#writing-nested-elements), which frames
every element. Both calls can use another length field than the
document's, so a tree parsed with one-byte lengths can be written with
four-byte lengths, for example.

`<opentlv/document/encode.h>` declares the C99 interface described here.
The `OpenTLV::document` target defines the functions.
[Document Parsing, Builder and Serialization](https://github.com/OpenTLV/opentlv/issues/124)
covers the other wire functions, described in the
[import contracts](document-import.md).

## Generic destinations

`opentlv_document_measure_format` and `opentlv_document_encode_format`
select all roots with a null node, or exactly one subtree with its handle.
A null format selects the home encoding. Home measurement reads the cached
extent in constant time. A copied Fixed descriptor matches by settings.
Custom descriptors match by operations, capabilities and context identity.

Call `opentlv_document_requirements` for the selection and destination.
It returns counts in typed entries. Supply disjoint, aligned arrays through
`opentlv_document_workspace_t`. A null workspace supplies zero entries.

| Workspace member | Entries required |
| --- | --- |
| `measure_frames` | One per open constructed node for a different destination, zero for home. |
| `constructed_sizes` | One `size_t` per selected constructed node for encoding to a different destination. |
| `write_frames` | One `opentlv_write_frame_t` per open constructed node during encoding. |

Measurement uses only the first array. General destination measurement
visits children before parents, checking each stored identifier, kind and
value length. Encoding also saves the child byte count of each container
in preorder, then passes that count to the structural writer at BEGIN.
The destination may exceed the home byte limit. It must support measured
BEGIN, and the complete selection must fit its wire and native ranges.

A supplied capacity whose array size exceeds `SIZE_MAX` returns
`OPENTLV_ERR_OVERFLOW`. Short workspace returns `OPENTLV_ERR_DEPTH` before
the first destination measurement callback. After successful preflight, short output returns `OPENTLV_ERR_BUFFER_TOO_SHORT` with the required count.
Other failures preserve that count. These checks precede the first output
write. Custom emitters must fulfill the post-measurement contract. Separate
readers may measure or encode concurrently with disjoint scratch and output.
The Fixed entry points below use their original workspace types.

## Module and headers

| Header | Contents |
| --- | --- |
| `opentlv/document/encode.h` | `opentlv_document_measure` and `opentlv_document_encode`. |

The encoding header includes `opentlv/document/document.h` and Core headers
only. Formats and frames are Core types, so a consumer compiles the header
without IO. Encoding calls the Tree Writer, which the `OpenTLV::document`
library links from `OpenTLV::io`, as it does the Tree Reader for import.
Generic import and encoding use the cursors in `OpenTLV::format_io`.
The C umbrella `<opentlv/tlv.h>` does not include the encoding header.

## Example

The input is the [import example](document-import.md#example): root `20`
holds `01 = AA` and an empty `21`, and root `02` is empty. The program
parses it, measures the document with two-byte little-endian lengths and
encodes it in that format.

```c
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>

/* Tags 20 and 21 are constructed. Every other one-byte tag is primitive. */
static opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    *kind = (tag->data[0] == 0x20 || tag->data[0] == 0x21) ? OPENTLV_KIND_CONSTRUCTED
                                                           : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int main(void)
{
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {classify, NULL}, NULL, 2, 64, 255, 0};
    /* The document's tags with two-byte little-endian lengths. */
    const opentlv_fixed_format_t wider = {{1}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};
    const uint8_t input[] = {0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};
    opentlv_frame_t frames[2]; /* max_depth frames, one per level of nesting. */
    uint8_t output[13];
    size_t size = 0, written = 0;
    opentlv_document_t *document = NULL;
    opentlv_result_t result = opentlv_document_parse(&options, input, sizeof input, frames, 2, &document);
    if (result == OPENTLV_OK) {
        /* Each of the four headers grows by one byte, so size is 13. */
        result = opentlv_document_measure(document, NULL, &wider, &size);
    }
    if (result == OPENTLV_OK && size <= sizeof output) {
        /* 20 07 00 01 01 00 AA 21 00 00 02 00 00 */
        result = opentlv_document_encode(document, NULL, &wider, output, sizeof output, frames, 2,
                                     &written);
    }
    opentlv_document_destroy(document);
    return result == OPENTLV_OK && written == 13 ? 0 : 1;
}
```

## What is encoded

Both functions take a `node`. A null `node` selects the whole document: its
roots in document order, each followed by its descendants. A node of the
document selects that node and its descendants, as if it were the only
root. The selection's encoding is the byte sequence that a Tree Writer
produces from its depth-first events:

- Siblings keep their order, and duplicate tags stay. Nothing is sorted or
  merged.
- Each node is written with the kind stored when it was inserted. A
  constructed node is written as a `BEGIN` and its `END`, with its children
  in between, and a primitive node as an `ELEMENT` with its owned payload.
- A constructed node's length counts the encoded size of its children in
  the destination format.

In the document's own format, the selection's encoding is the span that it
occupies in the document's encoding. A parsed document therefore encodes
back to its input. An empty document encodes as zero bytes.

## Destination formats

The `format` argument is the destination format. It must be a valid Fixed
TLV format with the document's tag width. Its length field can have any
valid width and byte order. A destination with a different tag width
returns `OPENTLV_ERR_INVALID_TAG_SIZE`, because the document's tags cannot be
written in it.

Each header changes by the difference between the two length widths, and
every node adds exactly one header. A destination whose length field is
*d* bytes wider therefore adds *d* bytes for every node encoded, and one
that is narrower removes them.

- **Same width.** Byte order alone never changes a size. The document's
  limits already keep every length within the field.
- **Wider field.** Every value still fits. A value grows by at most
  (1 + *m*) / (1 + *n*) times, or 4.5 times, when the field grows from *n*
  to *m* bytes, because each descendant takes at least 1 + *n* bytes of it.
  The field's limit grows at least 256 times. Only the total can exceed
  `SIZE_MAX`, which returns `OPENTLV_ERR_OVERFLOW`.
- **Narrower field.** Every size shrinks, so nothing overflows. A payload
  or a constructed value that the narrower field cannot hold returns
  `OPENTLV_ERR_INVALID_LENGTH`. Every length shares the field, and a root's
  value contains every value below it, so the check of each selected root
  covers its descendants.

## Measuring

`opentlv_document_measure` stores the size of the selection's encoding in the
destination format in `*size`. It is the number of bytes that
`opentlv_document_encode` writes. It checks, in this order:

1. `OPENTLV_ERR_NULL_ARG` for a null `document`, `format` or `size`.
2. `OPENTLV_ERR_INVALID_ARG` for a `node` of another document.
3. The format, as [`opentlv_fixed_format_header_size`](fixed-tlv.md#checking-boundaries)
   does: `OPENTLV_ERR_INVALID_ARG` for an invalid format, or `OPENTLV_ERR_OVERFLOW`
   for a header wider than `SIZE_MAX`.
4. `OPENTLV_ERR_INVALID_TAG_SIZE` for a tag width other than the document's.
5. With a narrower length field, `OPENTLV_ERR_INVALID_LENGTH` for the first
   selected root, in document order, whose value the field cannot hold.
   With a wider one, `OPENTLV_ERR_OVERFLOW` when the encoding would exceed
   `SIZE_MAX`.

On failure `*size` is unchanged. Each node records the encoded size of its
children, so measuring in the document's header width takes constant time.
Another width needs the number of nodes encoded. For a wider field, the
whole document's count is stored too, and a node counts its descendants.
For a narrower field, the call counts the nodes of each selected root. It
counts without recursion and takes time proportional to the nodes counted.

## Encoding

`opentlv_document_encode` writes the selection's encoding into
`data[0..capacity)` in the destination format and stores its size in
`*written`. Bytes from `*written` to `capacity` are unchanged. `data` can be
null when `capacity` is zero, so an empty selection needs no buffer.

The call initializes a Tree Writer on the caller's output and workspace and
writes the selection's events with it. The writer's classifier reports the
kind stored in each node. The document's classifier is never called, so a
classifier that would now answer differently cannot change the output or
make it fail.

### Workspace

The caller supplies the Tree Writer's workspace, `frame_capacity` frames of
`opentlv_frame_t`, as described in [depth and workspace](structural-io.md#depth-and-workspace).
Every open constructed node of the selection takes one frame, so a selection
whose constructed nodes are nested *k* deep needs *k* frames. The levels
above a selected node take none. A selection with no constructed node needs
none, and `frames` can then be null with a `frame_capacity` of zero.

The document's `max_depth` bounds the nesting of every selection. With at
least `max_depth` frames, the call writes in a single pass. With fewer,
it first walks the selection to check its depth, so that a workspace that
is too small fails before any byte is written. Pass `max_depth` frames when
that many fit in memory, as for a [parse](document-import.md#workspace-and-limits).

The workspace's contents are unspecified after the call. It must not
overlap the output or the document's storage.

### Capacity and sizing

The call measures the selection before writing. If the encoding does not fit
`capacity`, it returns `OPENTLV_ERR_BUFFER_TOO_SHORT`, stores the required size
in `*written` and writes nothing. A call with a null `data` and a zero
`capacity` therefore reports the size, as [`opentlv_element_write`](fixed-tlv.md#writing-elements)
does. `opentlv_document_measure` reports the same size without the output
arguments.

### Failure

Every failure writes no output byte. Only `OPENTLV_ERR_BUFFER_TOO_SHORT`
changes `*written`. Encoding checks, in this order:

1. `OPENTLV_ERR_NULL_ARG` for a null `document`, `format` or `written`, a null
   `data` with a nonzero `capacity`, or a null `frames` with a nonzero
   `frame_capacity`.
2. `OPENTLV_ERR_INVALID_ARG` for a `node` of another document.
3. The format, the tag width and the encoded size, as steps 3 to 5 of
   [measuring](#measuring).
4. `OPENTLV_ERR_BUFFER_TOO_SHORT` when the encoding exceeds `capacity`.
5. `OPENTLV_ERR_DEPTH` when the selection nests more constructed nodes than
   `frame_capacity`.

The checks leave the Tree Writer nothing to reject, so writing always
succeeds. Encoding takes time proportional to the nodes plus the bytes
written, and the depth walk of a small workspace adds a pass over the
nodes.

## Reading the document

Measuring and encoding only read the document. They never allocate, release
or classify, and they never change the tree, its handles, views or
revision. They may run concurrently with other read-only calls on the same
document, as described under [threads and reentrancy](document.md#threads-and-reentrancy).
Neither function recurses, so stack use does not grow with depth.

The output and the workspace must not overlap each other or the
document's storage, including the tag and payload views that
`opentlv_document_element` returns.

## C++17 requirements

The encoding header compiles as C++17, and its functions have C linkage.
The C++17 wrappers of [#125](https://github.com/OpenTLV/opentlv/issues/125)
follow the [Document requirements](document.md#c17-requirements). Wrapper
operations are `noexcept` and return `OPENTLV_NODISCARD opentlv::result`.

## Compatibility

The [v0.2.0 inventories](api-abi.md#additions-for-v020) record the encoding
header and its two functions. Encoding adds no type or result code. Later
changes follow the [compatibility policy](architecture.md#compatibility).

## Verification

The [header check](architecture.md#verification) compiles the encoding
header with only the Core and Document headers available, in C99, C11, C17,
C23 and C++17. It compiles the [example](#example) the same way in C99 and
C++17, and checks both signatures against the
[Document inventory](../tests/baselines/v0.2.0/document.h), as
`abi-layout` does on x86 and x64. The [coverage gate](coverage.md#public-api-behavior)
maps each function to a behavioral test.

The `DocumentEncode` [unit tests](../tests/document/encode_test.cpp) encode
the example, each of its subtrees, an empty document without a buffer, flat
roots with duplicate tags, and trees after insertions, replacements and
erasures. A nested node with siblings before and after it, and each of
its descendants, encodes to exactly its own span, without a sibling or
an ancestor. They write the same tree with one-, two-, four- and
eight-byte lengths in both byte orders. A root value of exactly 255 bytes fits a
one-byte field, and 256 bytes in a payload or in a constructed value does
not. Roots grown to `SIZE_MAX` without storage check the overflow at its
boundary. Every short capacity reports the required size, and too few frames
fail for the document and for a subtree, with and without a `max_depth`
that covers them. Each argument and format error follows the documented
order. No failure writes an output byte. With a classifier that has changed
its answers, encoding still writes the stored kinds and never calls it,
allocates or changes the document. A chain of 1,000 levels is encoded
without recursion.

The `DocumentEncodeModel` integration test parses seeded random inputs in
four formats, checks that each encodes back to its input, and applies
random insertions, erasures and replacements. After each step, it measures
and encodes the whole document and every subtree in all eight destination
length fields and compares the result, size and bytes with the independent
[reference writer](../tests/integration/structure_model.hpp). A buffer one
byte short and a workspace one frame short must fail without writing.

The `DocumentWire` [integration tests](../tests/integration/document_wire_test.cpp)
encode documents after wire-backed edits. A literal document must encode to
literal bytes in one-, two- and four-byte length fields, including a root
value of exactly 255 bytes, and a payload of 256 bytes must not narrow to a
one-byte field. After each seeded edit, the whole document and every node
must encode as the reference writer encodes an independent model of the
tree: the document with every length field, and each node with its own and
an eight-byte one, which counts the nodes that the edit linked. Each seeded
document is encoded with every length field, parsed back
in that format and encoded in its own format, which must reproduce its
input.

The [allocation probe](testing.md#heap-allocation-and-binary-size) checks
that encoding every [Document workload](testing.md#document-workloads) never
reaches the C allocators, and the Document benchmark records its time per
node.

## Mixed BER encoding

Use `opentlv_document_node_form` and `opentlv_document_set_form`, or
`document::node_form` and `document::set_form` in C++17. New containers
start definite. Primitive nodes always use definite form. A form change
preserves the node handle and increments the revision once. Setting the
existing form leaves the revision unchanged. On failure, the revision, forms
and cached sizes remain available for retry.

Measurement and serialization use the stored forms for either a forest or a
selected subtree. For example, importing `30 80 04 81 01 AA 00 00` and
encoding the forest produces `30 80 04 01 AA 00 00`. Encoding only its
primitive child yields `04 01 AA`. Changing the container to definite
produces `30 03 04 01 AA`. Each edit propagates the child's complete
encoded extent, including any EOC, through every ancestor before commit.

Use `opentlv_document_requirements` to size the caller-owned workspace.
Home measurement reads cached sizes. Encoding with a destination descriptor
that has different limits preflights the complete selection against those
limits before writing. Measurement and encoding allocate no heap storage.
See [BER import and source spans](document-import.md#ber-container-forms-and-source-spans)
for byte-exact copies.
