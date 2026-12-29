# Document import contracts

Wire import turns framed input into an owned [Document](document.md).
`opentlv_document_parse` reads one complete input buffer into a new document.
A builder takes [structural events](structural-io.md#structural-events) one
at a time and publishes the document when the caller finishes it, so a
stream of roots can be imported as its buffers arrive. Parsing frames every
element with the [Tree Reader](structural-io.md#reading-nested-elements).
The Tree Reader also frames elements for atomic
[wire-backed edits](#editing-from-wire). The
[encoding contracts](document-encode.md) cover the way back to Fixed TLV.

`<opentlv/document/import.h>` declares the C99 interface described here.
The `OpenTLV::document` target defines the functions.
[Document Parsing, Builder and Serialization](https://github.com/OpenTLV/opentlv/issues/124)
covers this work and [encoding](document-encode.md).

## Generic import

`opentlv_document_parse_format` reads zero or more complete roots in the home
format. Supply one `opentlv_read_frame_t` per open constructed node. The
descriptor must support structural read and measurement. The reader bounds
children by the decoded value interval and resumes after the trailer.
The document measures each constructed value after all its children have
been accounted for. A decoder may accept a wider length field than its
encoder emits, so canonical home size can already differ from source size
at revision zero.

`opentlv_document_insert_subtree_format` requires exactly one complete
element. Its offsets start at the supplied buffer. The generic constructed
insert and replace calls take a semantic root tag plus a wire sequence of
children. The root has no recorded span and child offsets start at the first
byte of that sequence. These calls stage the complete subtree with the
document allocator and publish it after checking the containing ancestors.

`opentlv_document_builder_create_format` accepts the same options as generic
creation. `opentlv_document_builder_add_source` accepts a complete source
span with BEGIN or ELEMENT. Pass null for semantic input. A custom-format
builder accounts for open identifiers and completed children as it goes,
then validates the final container and charges its remaining framing on END.
A rejected END leaves the container open for another child and a retry.

With source recording enabled, `opentlv_document_source_span` returns the
original start and complete encoded extent, including any trailer. Its
`present` flag distinguishes an observed span beginning at zero from a node
without a source. The location of a surviving node persists across edits.
The following examples use the Fixed entry points and their frame layout.

## Module and headers

| Header | Contents |
| --- | --- |
| `opentlv/document/import.h` | The opaque builder type, `opentlv_document_parse`, the wire-backed edits, the four builder functions and source locations. |

The import header includes `opentlv/document/document.h` and Core headers
only. Events, frames and classifiers are Core types, so a consumer compiles
the header without IO. Parsing calls the Tree Reader, so the
`OpenTLV::document` library links `OpenTLV::io`. Core and IO still never
include or link Document. The C umbrella
`<opentlv/tlv.h>` does not include the import header.

## Example

The input is the [structural example](structural-io.md#example): root `20`
holds `01 = AA` and an empty `21`, and root `02` is empty. Tags `20` and
`21` are constructed. The program parses the input with a workspace of two
frames and reads the first child of the first root from the document.

```c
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
    /* Format, classifier, default allocator, depth, node and size limits, flags. */
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {classify, NULL}, NULL, 2, 64, 255, 0};
    const uint8_t input[] = {0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};
    opentlv_frame_t frames[2]; /* One frame per level of nesting. */
    opentlv_element_t element = {{NULL, 0}, {NULL, 0}};
    opentlv_document_t *document = NULL;
    const opentlv_document_node_t *root = NULL, *child = NULL;
    opentlv_result_t result = opentlv_document_parse(&options, input, sizeof input, frames, 2, &document);
    if (result == OPENTLV_OK) {
        result = opentlv_document_first_child(document, NULL, &root);
    }
    if (result == OPENTLV_OK) {
        result = opentlv_document_first_child(document, root, &child);
    }
    if (result == OPENTLV_OK) {
        /* The view points into the document's copy of 01 = AA, not into input. */
        result = opentlv_document_element(document, child, &element);
    }
    opentlv_document_destroy(document);
    return result == OPENTLV_OK && element.value.size == 1 ? 0 : 1;
}
```

## Parsing a complete input

`opentlv_document_parse` creates a document from `options` as
[`opentlv_document_create`](document.md#creating-a-document) does. It then reads
`data[0..size)` with a Tree Reader that uses `options->format`,
`options->classifier` and the caller's workspace, and turns each event into
a node.

| Event | Effect |
| --- | --- |
| `BEGIN` | Append a constructed node with no children to the innermost open node, or as a root, and open it. |
| `ELEMENT` | Append a primitive node with copies of the tag and payload. |
| `END` | Close the innermost open node. |

When the reader returns `OPENTLV_END`, the parse stores the document in
`*document` and returns `OPENTLV_OK`. The new document has these properties:

- Its roots are the input's root elements, and each node's children are
  the element's children, in wire order. Duplicate tags stay, and nothing is
  sorted or merged.
- Each node has the kind that the Tree Reader's classification gave its
  element. The parse calls the classifier once per element. Later
  insertions call the same classifier, which must keep returning the same
  kind for the same tag bytes.
- Its encoding is the input. A Tree Writer that writes the document's
  depth-first events reproduces `data[0..size)` byte for byte, because Fixed
  TLV has [one encoding](structural-io.md#structural-events) for each
  element sequence.
- Its revision is 0, as for a newly created document. Its handles and views
  become valid when the call returns.

A `size` of zero parses into a document with no roots, and `data` can then
be null. Any number of roots is valid.

The document copies every tag and primitive payload during the call. The
input need only stay valid and unchanged until the call returns, and no node
points into it. A document created with `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS`
records where each node lay in the input, as described under
[source locations](#source-locations).

### Workspace and limits

The caller supplies the Tree Reader's workspace, `capacity` frames of
`opentlv_frame_t`, as described in [depth and workspace](structural-io.md#depth-and-workspace).
It is scratch storage for the call, and its contents are unspecified
afterwards. It must not overlap the input. `frames` can be null when
`capacity` is zero, which parses flat input.

A constructed element at depth *d* occupies frame *d* of the workspace and
must lie below the document's `max_depth`, so both *d* < `capacity` and
*d* < `max_depth` must hold. The parse returns `OPENTLV_ERR_DEPTH` at the first
constructed element that breaks either. Pass `max_depth` frames when that many fit in memory. With a larger
`max_depth`, such as `SIZE_MAX`, the workspace capacity is the depth limit
of the parse. A primitive element can be a child of the deepest open
element.

The other [document limits](document.md#limits-and-checked-arithmetic) apply
as each node is added. `OPENTLV_ERR_LIMIT` is returned at the first element that
would make the live nodes exceed `max_nodes`, or the encoding exceed
`max_size`. After each `BEGIN` or `ELEMENT`, the document's encoding is as
long as the input up to the end of that header or payload. The size limit
therefore stops the parse at the first `BEGIN` whose header, or `ELEMENT`
whose payload, ends past byte `max_size` of the input. Every parsed element
fits the format's length field, and every parent's length covers its
children, so parsing never returns `OPENTLV_ERR_INVALID_LENGTH` or
`OPENTLV_ERR_OVERFLOW` for input bytes.

Parsing allocates only the document's record and its nodes' storage,
through the options' [allocator](document.md#allocation). It allocates no
traversal state: the Tree Reader uses the caller's frames, and the parse
keeps only the innermost open node. Each element takes time proportional to
its depth plus the bytes copied, as an insertion does. No step recurses, so
stack use does not grow with depth.

### Failure

A failed parse publishes no document. `*document` is unchanged. Before
returning, the call releases every block it allocated, including the nodes
of elements that it had already imported, so the allocator's outstanding
blocks are the same before and after the call. The classifier and the
allocator may have been called.

The parse checks, in this order:

1. `OPENTLV_ERR_NULL_ARG` for a null `options` or `document`, a missing
   classifier callback, an allocator with a missing callback, a null `data`
   with a nonzero `size`, or a null `frames` with a nonzero `capacity`.
2. The format: `OPENTLV_ERR_INVALID_ARG` or `OPENTLV_ERR_OVERFLOW`, as in
   `opentlv_document_create`.
3. `OPENTLV_ERR_ALLOCATION` for the document's record, before any input is read.
4. Each element in wire order, stopping at the first that fails. For one
   element:
   1. Framing within its parent's value, or within the input for a root:
      `OPENTLV_ERR_TRUNCATED` for a root that extends past the input, or
      `OPENTLV_ERR_NESTING` for a child that extends past its parent.
   2. Classification. A classifier error is returned unchanged. `OPENTLV_END`
      or no valid kind becomes `OPENTLV_ERR_INVALID_ARG`.
   3. `OPENTLV_ERR_DEPTH` for a constructed element at a depth of `capacity` or
      more, or of `max_depth` or more.
   4. `OPENTLV_ERR_LIMIT` for `max_nodes`, then for `max_size`.
   5. `OPENTLV_ERR_ALLOCATION` for the node's storage.

Elements after the failing one are neither read nor classified. The parse
returns the result of a [builder](#building-from-events) that receives the
Tree Reader's events and then finishes. The builder would classify each
element a second time, and the parse does not.

The parse reports no diagnostic. To locate malformed input, read it with
`opentlv_tree_reader_next_with_diagnostic` and pass the events to a builder.
The classifier can cancel a parse by returning an error, for example a code
that OpenTLV does not assign. The parse returns that code unchanged and
publishes nothing.

## Building from events

A builder owns an unfinished document until it publishes it. The caller
cannot reach the unfinished document, so it has no handles or views of it.

| Function | Effect |
| --- | --- |
| `opentlv_document_builder_create` | Validate and copy the options as `opentlv_document_create` does, and create a builder with an empty, unfinished document. It returns the same results. On failure `*builder` is unchanged and nothing remains allocated. |
| `opentlv_document_builder_add` | Add one event to the unfinished document. |
| `opentlv_document_builder_finish` | Publish the document when no node is open. |
| `opentlv_document_builder_destroy` | Release the builder and any document it has not published. A null builder is ignored. |

### Events

The builder accepts the event sequences that a
[Tree Writer](structural-io.md#writing-nested-elements) accepts, and reads
the same members. A `BEGIN` appends a constructed node with no children
to the innermost open node, or as a root, and opens it. An `ELEMENT` appends
a primitive node with copies of its tag and payload. An `END` closes the
innermost open node. The builder ignores the depth, the value bytes of a
`BEGIN` and the element of an `END`. It also ignores the offset and the
value size of a `BEGIN`, unless the document records
[source locations](#source-locations). These are reader outputs, and the
builder derives the position and depth from the events it has accepted.
The events can come from one Tree Reader, from several readers in turn, or
from the caller.

Each `BEGIN` or `ELEMENT` is checked like an
[insertion](document.md#failure-precedence) at the end of the innermost
open node, after the checks of the event itself. Adding an event checks, in
this order:

1. `OPENTLV_ERR_NULL_ARG` for a null `builder` or `event`.
2. `OPENTLV_ERR_INVALID_ARG` after a successful finish, for an unknown event
   kind, or for an `END` with no open node.
3. The tag of a `BEGIN`, or the tag and payload of an `ELEMENT`, in the
   order used by [`opentlv_fixed_format_element_size`](fixed-tlv.md#checking-boundaries):
   `OPENTLV_ERR_NULL_ARG` for null bytes with a nonzero size,
   `OPENTLV_ERR_INVALID_TAG_SIZE`, `OPENTLV_ERR_NATIVE_SIZE`,
   `OPENTLV_ERR_INVALID_LENGTH` and `OPENTLV_ERR_OVERFLOW`.
4. Only when the document records source locations: `OPENTLV_ERR_OVERFLOW` when
   the header and the declared value size exceed `SIZE_MAX`, or when the
   location would end past `SIZE_MAX`.
5. Classification. A classifier error is returned unchanged. `OPENTLV_END` or
   no valid kind becomes `OPENTLV_ERR_INVALID_ARG`. A `BEGIN` whose tag is
   primitive, or an `ELEMENT` whose tag is constructed, returns
   `OPENTLV_ERR_INVALID_ARG`, even when its payload is empty.
6. `OPENTLV_ERR_DEPTH` for a `BEGIN` at a depth of `max_depth` or more.
7. `OPENTLV_ERR_INVALID_LENGTH` when the open root's value would no longer fit
   the length field, or `OPENTLV_ERR_OVERFLOW` when the open root's encoded size
   would exceed `SIZE_MAX`.
8. `OPENTLV_ERR_LIMIT` for `max_nodes`, then for `max_size`. An encoding longer
   than `SIZE_MAX` exceeds every `max_size`.
9. `OPENTLV_ERR_ALLOCATION` when the allocator returns null.

A `BEGIN` or `ELEMENT` calls the classifier once, before allocating. An
`END` never classifies, allocates or fails after step 2. Each event takes
time proportional to its depth plus the bytes copied.

A failed add changes nothing. It adds and removes no nodes, keeps the open
node and the depth, and releases every block that it allocated. The builder
stays usable, so the caller can retry the event, continue with other events
or destroy the builder. A failure never publishes the unfinished document.

### Finishing and cancelling

`opentlv_document_builder_finish` returns `OPENTLV_ERR_NULL_ARG` for a null
`builder` or `document`. It returns `OPENTLV_ERR_INVALID_ARG` while a `BEGIN`
has no matching `END`, or after a successful finish. On failure the builder
and `*document` are unchanged. On success `*document` receives the
document, whose revision is 0. The caller owns it and releases it with
`opentlv_document_destroy`. A builder that has received no events publishes an
empty document.

After a successful finish, the builder holds no document. Later adds and
finishes return `OPENTLV_ERR_INVALID_ARG`. The builder must still be destroyed,
which then releases only the builder. The published document and the
builder are independent, so either can be destroyed first.

`opentlv_document_builder_destroy` cancels a build. It releases the unfinished
document, if the builder still holds one, and then the builder. It never
calls the classifier, never fails and does not recurse. Destroy the builder
when an event source fails, for example when a Tree Reader returns
`OPENTLV_ERR_NESTING`.

### Ownership and memory

The builder copies each event's tag and payload during the call, so the
event and its bytes need only survive the call. They can point into a
reader's input, into the caller's buffer or into another document.

The builder allocates its own record and the document's storage with the
options' allocator. The number and sizes of its blocks are not part of the
contract. The document's parent links replace a frame stack, so the builder
needs no workspace, and its own state does not grow with depth. The
allocator and classifier contexts must stay valid until both the builder and
the published document have been destroyed.

A builder has no internal locking. Use it from one thread at a time.
Separate builders are independent, apart from contexts that they share. The
classifier and the allocator must not call the builder that invoked them.

## Resuming across buffers

The Tree Reader [requires complete input](structural-io.md#input-and-output-policy)
in one buffer and does not resume inside an element. The builder does not
change that: it resumes between events, never inside an element's bytes.
The reader publishes a root's first event only when the whole root lies in
its buffer. When framing finds an incomplete root, `reader.pos` points to
its first byte and the diagnostic identifies the incomplete tag, length or
value. A classifier can also return `OPENTLV_ERR_TRUNCATED` for a complete
element at any depth. Its diagnostic field is `OPENTLV_DIAGNOSTIC_FIELD_NONE`.

1. Create one builder.
2. Read with `opentlv_tree_reader_next_with_diagnostic` and pass each event to
   the builder. Propagate any builder error immediately.
3. On reader exhaustion or reader truncation with a measured field, every
   root before `reader.pos` has been added and no node is open. Keep the bytes
   from `reader.pos`, append the next chunk, and initialize a reader on that
   buffer. Propagate all other reader failures, including classifier rejection.
4. At the end of the stream, finish the builder if all bytes were consumed.
   Treat a remaining partial root as incomplete input. Destroy the builder
   on every exit.

The buffer must hold the largest root, because the reader frames a root
only when it is complete. The header of an incomplete root is framed again
with each new chunk, but the readers classify each element once, and the
builder adds and classifies each event once. The
builder never keeps input bytes, so the caller can reuse the buffer and the
workspace as soon as the reader is done with them.

The program below imports the [example](#example) input in two chunks. The
first chunk ends inside root `20`, so that root is added from the second
buffer.

```c
#include <opentlv/document/import.h>
#include <opentlv/io/reader/tree_reader.h>
#include <string.h>

static opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    *kind = (tag->data[0] == 0x20 || tag->data[0] == 0x21) ? OPENTLV_KIND_CONSTRUCTED
                                                           : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

/* Add every complete root in buffer[0..*size) and keep the rest at its start. */
static opentlv_result_t add_roots(opentlv_document_builder_t *builder, const opentlv_document_options_t *options,
                              uint8_t *buffer, size_t *size, opentlv_frame_t *frames, size_t capacity)
{
    opentlv_tree_reader_t reader;
    opentlv_event_t event;
    opentlv_result_t result = opentlv_tree_reader_init(&reader, buffer, *size, &options->format,
                                               &options->classifier, frames, capacity);
    if (result != OPENTLV_OK) {
        return result;
    }
    for (;;) {
        opentlv_diagnostic_t diagnostic;
        result = opentlv_tree_reader_next_with_diagnostic(&reader, &event, &diagnostic);
        if (result == OPENTLV_END ||
            (result == OPENTLV_ERR_TRUNCATED && diagnostic.field != OPENTLV_DIAGNOSTIC_FIELD_NONE)) {
            break;
        }
        if (result != OPENTLV_OK) {
            return result;
        }
        result = opentlv_document_builder_add(builder, &event);
        if (result != OPENTLV_OK) {
            return result;
        }
    }
    /* No node is open. Keep the bytes of an incomplete root for the next chunk. */
    memmove(buffer, buffer + reader.pos, *size - reader.pos);
    *size -= reader.pos;
    return OPENTLV_OK;
}

int main(void)
{
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {classify, NULL}, NULL, 2, 64, 255, 0};
    const uint8_t input[] = {0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};
    const size_t chunks[] = {4, 5}; /* The first chunk ends inside root 20. */
    uint8_t buffer[sizeof input];   /* Room for the kept bytes and the next chunk. */
    opentlv_frame_t frames[2];
    size_t size = 0, offset = 0, i;
    opentlv_document_builder_t *builder = NULL;
    opentlv_document_t *document = NULL;
    opentlv_result_t result = opentlv_document_builder_create(&options, &builder);
    for (i = 0; result == OPENTLV_OK && i < 2; ++i) {
        memcpy(buffer + size, input + offset, chunks[i]);
        size += chunks[i];
        offset += chunks[i];
        result = add_roots(builder, &options, buffer, &size, frames, 2);
    }
    if (result == OPENTLV_OK && size == 0) {
        /* The document holds both roots, as if the input had been parsed at once. */
        result = opentlv_document_builder_finish(builder, &document);
    }
    opentlv_document_builder_destroy(builder);
    opentlv_document_destroy(document);
    return result == OPENTLV_OK && size == 0 ? 0 : 1;
}
```

## Editing from wire

| Function | Input and effect |
| --- | --- |
| `opentlv_document_insert_constructed` | An element whose tag classifies as constructed and whose value encodes zero or more children. Insert the constructed node and its children before `before`. |
| `opentlv_document_replace_constructed` | The same input as constructed insertion. Replace the target and its descendants in its current position. |
| `opentlv_document_insert_subtree` | The exact encoded span of one primitive or constructed element. Insert it and its descendants before `before`. |

For insertion, a null `parent` selects the roots and a null `before`
appends. The parent must be constructed, and `before` must belong to
that parent or root sequence. All handles must belong to the destination.
All three calls use the destination's Fixed TLV format, classifier and
allocator. They classify each visited tag once and copy the tags and
primitive values into owned storage. Input may borrow the document's
bytes, including those of a subtree being replaced.

The scratch workspace holds one frame per open constructed element in the
input stream. For constructed-value edits, the stream consists of the
children, so the supplied root itself needs no frame. An empty value or one
containing only primitive children takes zero frames. For selected spans,
the stream includes the selected root, so a constructed root takes a frame.
The workspace must be disjoint from the input and document storage. The
document's `max_depth` counts all constructed ancestors, including the
destination's ancestors, regardless of workspace capacity.

### Selecting an element

A caller can use a Tree Reader to find an element and pass its exact
encoded span to `opentlv_document_insert_subtree`. A `BEGIN` or `ELEMENT`
provides its header offset and declared value length. Slice the same
source buffer at the event's `offset` for the format's header size plus
`event.element.value.size` bytes. The event's extent has already been
bounded by the source reader. The caller can use
[`opentlv_tree_reader_skip`](structural-io.md#skipping-an-element) on unrelated
constructed elements when looking for the selection. Materialization
reads and validates all descendants of the selected element. Bytes
outside the supplied span are untouched. An empty span or trailing bytes
in the span return `OPENTLV_ERR_INVALID_ARG`.

### Validation and commit

A constructed-value edit checks the required document, target and element
pointers, the destination position, the element's tag and value
representation, and the workspace pointer before classifying the tag.
The tag must classify as constructed. A subtree insertion checks the
document, input and workspace pointers before the destination position.
It then frames and classifies its first element and checks that its extent
is exactly the supplied span. The Tree Reader checks workspace capacity
as it opens a constructed element.

The edit then checks the root's destination depth, ancestor length and
native size, remaining node budget and resulting document size. A
replacement credits the full old subtree's bytes and node count. The
root and its descendants are built in detached storage. Each descendant
is framed and classified, checked against the remaining depth and node
limits, and allocated in wire order. An incomplete direct child of a
supplied constructed value returns `OPENTLV_ERR_TRUNCATED`. An incomplete
child inside a constructed element read by the Tree Reader returns
`OPENTLV_ERR_NESTING`.

A failure releases all detached nodes and leaves the tree, handles, views,
revision and optional output unchanged. The classifier and allocator may
have been called, and the workspace contents are unspecified. On success
the subtree is linked in the requested position and the optional output
receives its root handle. Each edit increments the revision once. Insertion
preserves every existing handle and view. Replacement invalidates the
removed subtree's handles and views and preserves all others. Build,
commit and cleanup use no recursion.

## Source locations

A document created with `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS` in the
[options](document.md#creating-a-document)' `flags` records where each node
that it imports from wire input lay in that input. Each recorded location
uses the structural IO coordinates of the node's `BEGIN` or `ELEMENT`
[event](structural-io.md#structural-events).

| Member of `opentlv_document_source_location_t` | Meaning |
| --- | --- |
| `offset` | The first tag byte, counted from the start of the input that the importing call read. |
| `size` | The header plus the declared value size: the element's encoded size in that input, including its descendants. |

`opentlv_document_source_location` stores the location of a node. It returns
`OPENTLV_ERR_NULL_ARG` for a null `document`, `node` or `location`, and
`OPENTLV_ERR_INVALID_ARG` for a node of another document. On failure
`*location` is unchanged. A node without a location gives a zero offset and
size. Every recorded location has a nonzero size, because a header takes at
least two bytes. Reading a location never allocates, calls the classifier or
changes the revision.

### Coordinate origin

The origin is the first byte of the input of the call that imported the
node.

| Import | Origin of `offset` |
| --- | --- |
| `opentlv_document_parse` | `data[0]`. Each node's location is its event's extent in the input. |
| `opentlv_document_builder_add` | The event's own `offset`, which the caller chooses. A `BEGIN` spans its header and its declared value size. |
| `opentlv_document_insert_constructed` and `opentlv_document_replace_constructed` | The supplied element's encoding, its header followed by its value. The new node lies at offset 0, and its children follow the header. |
| `opentlv_document_insert_subtree` | `data[0]`. The selected element lies at offset 0. |

A location never names its origin. A caller that mixes several imports in
one document, or wants another origin, adds the position of each input in
its own coordinate space:

- A builder records each event's `offset` unchanged. In the
  [chunked recipe](#resuming-across-buffers), the reader's offsets restart
  at each buffer. Add the number of stream bytes discarded before the
  buffer to each event's `offset` before adding it, and the locations match
  those of a whole-input parse.
- For a [selected element](#selecting-an-element), the event's `offset`
  locates the span in the source buffer. Add it to the locations of the
  materialized subtree to obtain source buffer coordinates.

The parse and the wire-backed edits read every element within their input,
so their locations always fit `size_t`. The builder checks each event's
location with checked arithmetic, as step 4 of its
[event checks](#events) describes. It does not check that a `BEGIN`'s
declared size covers its children, or that event offsets match a real input.

### Availability and edits

Without the flag, the document stores no location bytes, and every node
gives a zero location. With it, each node block holds an
`opentlv_document_source_location_t` after the node's bytes, also for a node without a
location. Locations live inside the node blocks, so recording them
allocates no additional blocks and keeps no pointer to the input. A block
too large for `size_t` with its location fails with `OPENTLV_ERR_ALLOCATION`
without calling the allocator, as described under
[allocation](document.md#allocation).

| Operation | Location of the new nodes |
| --- | --- |
| Parse, builder `BEGIN` or `ELEMENT`, and wire-backed edits | Recorded as above. |
| `opentlv_document_insert` and `opentlv_document_replace` | None. The node is copied from an element, not from wire input. |

A recorded location describes the input at import time and never changes.
Later insertions, erasures and replacements leave every surviving node's
location as it was, even when the node's encoded size or position in the
document's encoding changes. An erased or replaced node's location ends
with its handle. Handles, views and the revision follow the same rules as
without the flag.

## C++17 requirements

The import header compiles as C++17, and its functions have C linkage. The
C++17 wrappers of [#125](https://github.com/OpenTLV/opentlv/issues/125)
follow the [Document requirements](document.md#c17-requirements). A
move-only builder owner calls `opentlv_document_builder_destroy` in its
destructor. Parsing and finishing hand the document to a document owner.
Wrapper operations are `noexcept` and return `OPENTLV_NODISCARD opentlv::result`.

## Compatibility

The [v0.2.0 inventories](api-abi.md#additions-for-v020) record the import
header, the opaque `opentlv_document_builder_t`, `opentlv_document_source_location_t` and
the nine declared functions. Source locations add the `uint32_t flags`
member at the end of `opentlv_document_options_t` and its
`OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS` bit. Wire import adds no result code.
Code that sets the options member by member must set `flags`, to zero for
the earlier behavior. A positional initializer that omits it leaves it zero,
but compilers can warn about the missing member. Later changes follow the
[compatibility policy](architecture.md#compatibility).

## Verification

The [header check](architecture.md#verification) compiles the import header
with only the Core and Document headers available, in C99, C11, C17, C23 and
C++17. It compiles the [example](#example) the same way in C99 and C++17, and
the [chunked example](#resuming-across-buffers) with the IO headers. It
checks the nine signatures against the
[Document inventory](../tests/baselines/v0.2.0/document.h), as `abi-layout`
does on x86 and x64. The [coverage gate](coverage.md#public-api-behavior)
maps each import function to a behavioral test.

The `ImportModel` integration tests check an executable statement of this
contract, the [import model](../tests/integration/import_model.hpp). Its
builder predicts each event's result in the order above with the
independent [Document model](../tests/integration/document_model.hpp), and
its parser passes the builder each event of the
[reference reader](../tests/integration/structure_model.hpp) as it is
read. The tests parse the example, empty input, duplicate tags and wider
formats, encode each parsed tree back to its input, and check that a
published document has revision 0. They check truncated and nested input,
both depth limits, node and size limits at their boundaries, classifier
errors, and allocation failures behind every other check. For each kind of
failure, they record the tags that the classifier sees, so a parse that
classifies an element twice or reads past the failure does not pass. They
also check which builder events classify, builder event sequences and
finishing, and the chunked recipe
with the real Tree Reader at every split of a stream into two and three
chunks, including streams that end inside a root or hold a nesting error.

The `DocumentImport` integration tests hold the implementation to the
model. They parse the model's vectors and seeded random inputs in four
formats, including cut, changed and extended inputs, with workspaces and
limits from zero to unlimited. Each parse must return the model's result,
classify the same tags in the same order and publish the model's tree at
revision 0, which encodes back to its input. Each parse is repeated with a
failure at every allocation request, and a failed parse must leave the
output and no block behind. Seeded random events, some malformed and some
with a refused allocation, must give the builder model's result for every
add and finish. The chunked recipe with the Tree Reader must publish the
whole-input document at every split.

The [Document unit tests](../tests/document/import_test.cpp) check the
copies of tags and payloads, which outlive the input and the workspace, and
the argument, limit, length-field and `SIZE_MAX` checks in the documented
order. They check unrepresentable node blocks, a failure at each allocation
of a parse or a build, finishing, and cancelling with open nodes. Every
failed add leaves the tree, counts, open node and blocks unchanged. Parsing
and building 1,000 levels deep, and cancelling a build that deep, do not
recurse.

The `DocumentWireEdit` tests check nested and empty constructed values,
borrowed bytes, destination validation, malformed input, exact limits and
rollback at every allocation in a subtree. The integration tests select a
nested element after skipping another element with the Tree Reader, then
materialize that subtree and a primitive with a multi-byte little-endian
format. They verify the imported order and bytes after discarding the
source.

The `DocumentSourceLocation` unit tests compare the node blocks of the same
parse with and without the flag: without it, each block ends with the
node's tag or payload, and with it each block grows by exactly one
`opentlv_document_source_location_t`. They check nested parse locations, builder
offsets and declared sizes, unknown flags, argument checks, the builder's
`SIZE_MAX` boundary before classification, and locations relative to
constructed values and selected spans. After plain and wire-backed edits,
surviving nodes keep their locations and nodes copied from elements have
none. Failed parses and edits at every allocation request leave no block,
and the location counts in the largest representable node block. The
`DocumentImport` integration tests parse seeded random inputs in four
formats and compare each node's location with the extent of the
[reference reader](../tests/integration/structure_model.hpp)'s event. A
builder fed through the chunked recipe at a random split, with offsets
moved to stream coordinates, must record the same locations.

The `DocumentWire` [integration tests](../tests/integration/document_wire_test.cpp)
check the import functions together with editing and
[encoding](document-encode.md). A literal input is parsed and edited from
wire input three levels deep, and each step must encode to literal bytes,
with the recorded locations unchanged. Seeded parses and wire-backed edits in
four formats, with and without source locations, must match an independent
tree model node by node: tags, payloads, kinds, parents, handles and
locations. Each edit is tried with a workspace one frame short and with a
refused allocation at every request, and each failure must leave the
encoding, revision, outstanding blocks and handles unchanged. Each element
that the Tree Reader selects is inserted into an empty document and must
encode to its span. Each parsed document is rebuilt from its own events
through the builder, with every allocation refused once, and builds
cancelled after every event leave no block. Truncated, extended and
length-damaged spans and constructed values must fail with the documented
result. Every input is overwritten when its call returns, and no call may
write past the workspace capacity.

## BER container forms and source spans

Link `OpenTLV::document` and `OpenTLV::ber`. Set the home descriptor with
`opentlv_format_init_ber` and import using `opentlv_document_parse_format`,
or use the corresponding `document::parse` overload in C++17. Provide one
read frame per open container. Both the Document and descriptor depth limits
apply. Import validates all descendants, owns each raw tag and primitive
payload, and records the framing form of each container.

With `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS`, a node's source span covers
its entire original encoding. For an indefinite element the range ends after
its matching EOC. A builder can pass the form on BEGIN to
`opentlv_document_builder_add_form` and supply the complete source location
on END. A semantic node can omit the location entirely.

To copy an untouched revision-zero forest exactly, retain its immutable
input. For one subtree, copy the range returned by
`opentlv_document_source_span` from that input. Later edits preserve the
historical locations of surviving nodes. A wire subtree inserted by an edit
has offsets relative to the buffer supplied for that insertion.
