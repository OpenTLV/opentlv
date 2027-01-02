# Document contracts

A Document is an owned, mutable tree of TLV nodes. It holds copies of
every tag and primitive payload, so nothing it returns borrows the caller's
input. Nodes keep the order in which they were inserted, and duplicate tags
are allowed. The caller chooses the wire format, the tag classification
policy, the allocator and the limits when creating the document.

`<opentlv/document/document.h>` declares the C99 interface described here.
This page is the contract for the implementation issues of the
[Document Core epic](https://github.com/OpenTLV/opentlv/issues/123):
storage and lifecycle ([#138](https://github.com/OpenTLV/opentlv/issues/138)),
navigation and lookup ([#139](https://github.com/OpenTLV/opentlv/issues/139))
and editing ([#140](https://github.com/OpenTLV/opentlv/issues/140)). The
`OpenTLV::document` target defines every function that this header declares.
Use it from an embedded build or with the [installed Document target](cmake-integration.md#use-document-from-an-installed-package).
The [runnable C99 example](../examples/document.c) parses a buffer, erases
the second root and encodes the surviving roots in order.

## Home format and editing

`opentlv_document_create_format` takes `opentlv_document_format_options_t`.
Supply an initialized descriptor with logical measurement. A format with
intrinsic classification can use a zero-initialized classifier. If both
classifiers accept a tag, their kinds must agree. Keep the custom operation
table and context alive and immutable throughout the document's lifetime.

Each node owns its exact identifier length and octets. Lookup compares both
and visits duplicates in sibling order. A constructed node caches the sum of
its children's complete home encodings. An edit replaces the old contribution
at each ancestor and measures its new prefix, value and trailer. A one-byte
payload change can therefore change the document size by several bytes.
The final root sequence must fit `max_size`. An unrepresentable ancestor
can reject an erase as well as an insert or replacement. Failure preserves
the revision, every surviving view and all links.

The same navigation and semantic editing calls serve both options records.
The Fixed options and format-specific sizing rules below apply to
`opentlv_document_create`. Generic wire operations and caller-owned scratch
are described in [Document import](document-import.md#generic-import) and
[Document encoding](document-encode.md#generic-destinations).

## Module and headers

| Header | Contents |
| --- | --- |
| `opentlv/document/document.h` | Opaque document and node types, the allocator and options records, and the functions on this page. |
| `opentlv/document/export.h` | `OPENTLV_DOCUMENT_API`, the visibility annotation of Document functions. |
| `opentlv/document/import.h` | The builder type and the wire import functions of the [import contracts](document-import.md). |
| `opentlv/document/encode.h` | The measuring and encoding functions of the [encoding contracts](document-encode.md). |

The Document headers include only Core and Document headers, so a Document
consumer compiles without the IO headers. The Document library links Core,
and IO for the Tree Reader that [wire import](document-import.md) uses and
the Tree Writer that [encoding](document-encode.md) uses, never the reverse. Core and IO never include or link Document. The C umbrella `<opentlv/tlv.h>` keeps
exposing Core and IO only. Include the Document headers directly.

## Example

The format uses a one-byte tag and a one-byte length. Tag `20` is
constructed. The program inserts the root `20`, appends the child
`01 = AA BB`, finds the child and reads its owned copy. The document
encodes as `20 04 01 02 AA BB`.

```c
#include <opentlv/document/document.h>

/* Tag 20 is constructed. Every other one-byte tag is primitive. */
static opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    *kind = tag->data[0] == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int main(void)
{
    /* Format, classifier, default allocator, depth, node and size limits, flags. */
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {classify, NULL}, NULL, 4, 64, 255, 0};
    const uint8_t container = 0x20, child = 0x01, payload[] = {0xAA, 0xBB};
    opentlv_element_t element = {{&container, 1}, {NULL, 0}};
    opentlv_document_t *document = NULL;
    const opentlv_document_node_t *parent = NULL, *found = NULL;
    opentlv_result_t result = opentlv_document_create(&options, &document);
    if (result == OPENTLV_OK) {
        result = opentlv_document_insert(document, NULL, NULL, &element, &parent);
    }
    element.tag.data = &child;
    element.value.data = payload;
    element.value.size = sizeof payload;
    if (result == OPENTLV_OK) {
        /* The document copies the tag and payload during the call. */
        result = opentlv_document_insert(document, parent, NULL, &element, NULL);
    }
    if (result == OPENTLV_OK) {
        result = opentlv_document_find_child(document, parent, NULL, &element.tag, &found);
    }
    if (result == OPENTLV_OK && found != NULL) {
        /* The views now point into the document, not into payload. */
        result = opentlv_document_element(document, found, &element);
    }
    const int success = result == OPENTLV_OK && found != NULL;
    opentlv_document_destroy(document);
    return success ? 0 : 1;
}
```

## Creating a document

`opentlv_document_create` validates `opentlv_document_options_t`, copies it and
stores a new, empty document in `*document`. Every member is required.
There are no hidden defaults apart from the allocator.

| Member | Meaning |
| --- | --- |
| `format` | The Fixed TLV format of every node. Each tag has its tag width, and each node must be encodable with its length field. |
| `classifier` | The policy that decides whether an inserted tag is primitive or constructed, as in the [structural contracts](structural-io.md#classifying-tags). |
| `allocator` | The storage callbacks. Null selects `malloc` and `free`. |
| `max_depth` | Most constructed nodes on any path from a root, the number of frames a Tree Reader or Tree Writer needs for the document. |
| `max_nodes` | Most live nodes, counting primitive and constructed nodes. |
| `max_size` | Most bytes in the document's encoding. |
| `flags` | Zero, or `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS` to record where each node imported from wire input lay in that input. See [source locations](document-import.md#source-locations). |

Pass `SIZE_MAX` for a limit that should not restrict the document beyond
its arithmetic. A zero `max_depth` allows only primitive nodes, and a zero
`max_nodes` or `max_size` allows only an empty document.

Creation returns `OPENTLV_ERR_NULL_ARG` for a null `options` or `document`, a
missing classifier callback, or an allocator with a missing callback. An
invalid format returns `OPENTLV_ERR_INVALID_ARG` and a header wider than
`SIZE_MAX` returns `OPENTLV_ERR_OVERFLOW`, as with
[`opentlv_fixed_format_header_size`](fixed-tlv.md#checking-boundaries). A valid format
with an unknown bit in `flags` then returns `OPENTLV_ERR_INVALID_ARG`. A failed
allocation returns `OPENTLV_ERR_ALLOCATION`. On failure `*document` is unchanged
and nothing remains allocated. Creation never calls the classifier.

`opentlv_document_destroy` releases every node and then the document. A null
document is ignored. Destruction invalidates every handle and view of the
document. It never calls the classifier and never fails.

The document's encoding is the concatenation of its roots in document
order, each encoded in `format` with its children in place of its value.
It is the byte sequence that a Tree Writer produces from the document's
depth-first events. [`opentlv_document_encode`](document-encode.md) writes it,
in this format or with another length field.

## Allocation

The `opentlv_allocator_t` record holds two required callbacks and a context.
The document copies the record during creation. The context must stay valid
until the document has been destroyed.

- `allocate(context, size)` returns a block of at least `size` bytes,
  aligned like a block from `malloc`, or null if it cannot. `size` is never
  zero.
- `release(context, block, size)` receives a block that the same document
  allocated and the size it requested. The document releases each block
  exactly once and never passes null.

The document allocates its own record during creation, and storage for
each node and its owned bytes during insertion and replacement. The number
and sizes of the blocks are not part of the contract. A document created
with `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS` stores an `opentlv_document_source_location_t` with
every node, including nodes that have no location. Without the flag, a node
stores nothing for locations. Navigation, lookup,
reading and [encoding](document-encode.md) never allocate or release. Erasing and destruction only
release.

A null allocate result fails the operation with `OPENTLV_ERR_ALLOCATION`.
A block too large for `size_t` fails the same way, without calling the
allocator. The document never retries the request and never falls back to
`malloc` or another allocator. Before returning, a failed operation releases
every block that it allocated, so the allocator's outstanding blocks match
the document's live storage after every call.

The callbacks must not call the document that invoked them, and must
return normally. A `longjmp` or exception that leaves a callback
is undefined behavior. A context shared by several documents must
tolerate the calls those documents make, including from different threads.

## Ownership and lifetimes

The document owns its nodes and their bytes. An insertion copies the
element's tag and payload before the call returns. The element and its
bytes need only survive the call. They may point into the caller's buffer,
into a view returned by the same document, or into the node being replaced.

`opentlv_document_element` returns borrowed views of a node's owned tag and,
for a primitive node, its payload. A constructed node has an empty value
with a null data pointer. Its children are nodes, reached by navigation.
The views stay valid, and the bytes unchanged, until the node is
invalidated. Other mutations, including those of the node's parent and
siblings, do not move them. Do not write through a view.

## Tree structure

A document holds an ordered sequence of roots. A constructed node holds an
ordered sequence of children. A primitive node holds a payload and never
has children. Roots have depth 0. Each other node's depth is one more than
its parent's, as in [structural events](structural-io.md#structural-events).

The classifier decides each node's kind when the node is inserted. The
document calls `opentlv_classifier_classify` with the new tag, so the same rules apply.
It never infers a kind from tag bits. The kind is stored with the node and
never changes. The classifier must return the same kind for the same tag
bytes for the document's lifetime.

New nodes go where the caller puts them. Siblings keep their relative order
through every other edit, and nothing is ever sorted or merged.

## Navigation and lookup

Navigation and lookup take the document and return handles of the same
document. When the requested node does not exist, they store null and
return `OPENTLV_OK`.

| Function | Stores |
| --- | --- |
| `opentlv_document_first_child`, `opentlv_document_last_child` | The first or last child of `parent`, or the first or last root when `parent` is null. A primitive parent has no children. |
| `opentlv_document_next_sibling`, `opentlv_document_prev_sibling` | The node after or before `node` in its parent, or among the roots. |
| `opentlv_document_parent` | The constructed node that contains `node`, or null for a root. |
| `opentlv_document_kind` | The kind assigned when `node` was inserted. |
| `opentlv_document_element` | Views of the owned tag and payload of `node`. |
| `opentlv_document_find_child` | The first child of `parent`, or root when `parent` is null, after `after` whose tag bytes equal `tag`. A null `after` starts at the first child. |

Lookup compares the complete tag bytes of direct children in order. It
does not descend into grandchildren. To visit every duplicate, repeat the
call with the previous match as `after`. A tag whose width differs from
the format returns `OPENTLV_ERR_INVALID_TAG_SIZE`, and an `after` that is not a
child of `parent` returns `OPENTLV_ERR_INVALID_ARG`.

These functions never allocate, release, call the classifier, or change
the document or its revision. Navigation, kind and element reads take
constant time. Lookup takes time proportional to the children it compares.

## Editing

| Function | Effect |
| --- | --- |
| `opentlv_document_insert` | Copy `element` into a new node, inserted into `parent` before `before`. A null `parent` inserts a root. A null `before` appends. |
| `opentlv_document_erase` | Remove `node` and all its descendants and release their storage. |
| `opentlv_document_replace` | Remove `node` and its descendants and put a new node copied from `element` in the same position. |

`before` must be a child of `parent`, or a root when `parent` is null.
`parent` must be constructed. A new constructed node starts with no
children and requires an empty value in these editing functions. Add its
children with further insertions or use a
[wire-backed edit](document-import.md#editing-from-wire) to import a
constructed value or a selected element atomically.

The `node` output of an insertion and the `replacement` output of a
replacement are optional. On success they receive the new handle.

A replacement can change the node's kind. It checks every limit as if the
old subtree had already been removed, so replacing a node in a full
document succeeds when the new node is no larger. The element may borrow the
old node's bytes. The document copies them before releasing anything.

Erasing uses no allocation and makes no classifier calls. In a Fixed TLV
document it succeeds for any valid node handle. For a custom format, the
document measures the surviving ancestors before releasing the subtree. If
an ancestor cannot represent its new value or the result exceeds a document
limit, erasure returns the error and preserves the tree, revision, handles and
borrowed views.
Insertion and replacement call the classifier once, before allocating.

### Atomic failure

Every mutation either completes or leaves the document as it was. A
failed call adds and removes no nodes, keeps every handle and view valid,
leaves the revision unchanged and preserves its handle output. It releases
every block that it allocated. It may have called the classifier and the
allocator.

### Failure precedence

Insertion and replacement check, in this order:

1. `OPENTLV_ERR_NULL_ARG` for a null `document`, `node` (replacement) or
   `element`.
2. `OPENTLV_ERR_INVALID_ARG` for a `parent`, `before` or `node` of another
   document, a primitive `parent`, or a `before` that is not a child of
   `parent`.
3. The element's tag and value, in the order used by
   [`opentlv_fixed_format_element_size`](fixed-tlv.md#checking-boundaries):
   `OPENTLV_ERR_NULL_ARG` for null bytes with a nonzero size,
   `OPENTLV_ERR_INVALID_TAG_SIZE`, `OPENTLV_ERR_NATIVE_SIZE`,
   `OPENTLV_ERR_INVALID_LENGTH` and `OPENTLV_ERR_OVERFLOW`.
4. Classification. A classifier error is returned unchanged. `OPENTLV_END` or
   no valid kind becomes `OPENTLV_ERR_INVALID_ARG`, as in `opentlv_classifier_classify`. A
   constructed tag with a nonempty value returns `OPENTLV_ERR_INVALID_ARG`.
5. `OPENTLV_ERR_DEPTH` for a constructed node at a depth of `max_depth` or more.
6. `OPENTLV_ERR_INVALID_LENGTH` when the outermost ancestor's value would no
   longer fit the length field, or `OPENTLV_ERR_OVERFLOW` when an ancestor's
   encoded size would exceed `SIZE_MAX`. Each ancestor must fit the configured field.
7. `OPENTLV_ERR_LIMIT` when the live nodes would exceed `max_nodes`, then when
   the document's encoding would exceed `max_size`. An encoding longer than
   `SIZE_MAX` exceeds every `max_size`.
8. `OPENTLV_ERR_ALLOCATION` when the allocator returns null.

Erasing returns `OPENTLV_ERR_NULL_ARG` for a null argument and
`OPENTLV_ERR_INVALID_ARG` for a node of another document. Read-only functions
return `OPENTLV_ERR_NULL_ARG` for a null document, required node, lookup tag or
output, then `OPENTLV_ERR_INVALID_ARG` for a handle of another document or an
`after` outside `parent`. Lookup then checks the tag in the order used by
`opentlv_fixed_format_element_size`: `OPENTLV_ERR_NULL_ARG` for null bytes with a nonzero
size, then `OPENTLV_ERR_INVALID_TAG_SIZE` for the wrong width.

## Handles, identity and revision

A `const opentlv_document_node_t *` handle identifies one node. It becomes valid when
the node is inserted and stays valid, at the same address, until one of
these events invalidates it:

- Erasing the node or one of its ancestors.
- Replacing the node or one of its ancestors.
- Destroying the document.

No other operation, successful or failed, moves a node or invalidates a
handle. Two valid handles are equal exactly when they identify the same
node. This holds only for valid handles. After a replacement, the old
handle is invalid. Do not compare it with the new handle or use it to
identify the replaced node. The allocator can return the old address for
the new node, so the two pointers can be equal.

The document distinguishes three kinds of handle:

| Handle | Result |
| --- | --- |
| Null where a node is required | `OPENTLV_ERR_NULL_ARG`. A null `parent` means the root sequence, and a null `before` or `after` means the end or start of the sequence. |
| A valid node of another live document | `OPENTLV_ERR_INVALID_ARG`, with nothing changed. Each node records its document, so the check takes constant time. |
| An invalidated handle | Undefined behavior. The document keeps no registry or generation count, so it cannot detect a stale handle, including one whose address has been reused. |

`opentlv_document_revision` reads a 64-bit counter that starts at 0 and
increases by one with each successful insertion, erasure or replacement.
Failed calls and read-only calls never change it. A cache built at one
revision, such as an iterator position or a lookup result, still describes
the tree while the revision is unchanged. The counter wraps modulo 2⁶⁴.

## Limits and checked arithmetic

The document enforces these limits on every mutation:

- **Depth.** A constructed node must have a depth less than `max_depth`.
  A primitive node can be a child of any constructed node. A Tree Reader
  or Tree Writer with `max_depth` frames can therefore traverse the whole
  document.
- **Wire lengths.** Every tag, kind and home value length must be representable.
  For Fixed TLV this includes the configured tag width and length-field range.
- **Nodes and size.** The live nodes and the document's encoding stay within
  `max_nodes` and `max_size`.

The document adds sizes with checked arithmetic. A payload count must fit
`size_t`, and every encoded size must fit `size_t`, before anything is
committed. Each prefix contains at least one identifier byte, so `max_size`
also bounds the number of nodes.

Insertion and replacement take time proportional to the new node's depth
plus the bytes copied. Erasing takes time proportional to the node's depth
plus the nodes removed. Destruction takes time proportional to the nodes.
No Document function recurses, so stack use does not grow with depth.

## Threads and reentrancy

A document has no internal locking. Any number of threads can call
read-only functions on one document while no thread mutates or destroys it.
A mutation needs exclusive access. Separate documents are independent,
apart from any allocator context or classifier context they share.

The classifier and the allocator are called on the thread that called the
document function. Neither may call the document that invoked it.

## C++17 requirements

The C header compiles as C++17. Its functions have C linkage and its
records are trivially copyable. The [Document C++17 facade contract](document-cpp.md)
describes the move-only owner, borrowed mutable and const nodes, checked
traversal, ordered edits and subtree or whole-document encoding. Its [invalidation matrix](document-cpp.md#ownership-and-invalidation)
specifies which identities and byte views survive each operation.

## Compatibility

The [v0.2.0 inventories](api-abi.md#additions-for-v020) record the Document
headers, the 14 functions on this page and the layouts of `opentlv_allocator_t`
and `opentlv_document_options_t`. The [import contracts](document-import.md#compatibility)
add nine functions. The [encoding contracts](document-encode.md#compatibility) add two.
`opentlv_document_t` and `opentlv_document_node_t` are opaque. The
implementation may change their contents in any release. Before 1.0, a new
option member changes the options layout and is recorded as a breaking
change with migration guidance, following the
[compatibility policy](architecture.md#compatibility).

## Verification

The [header check](architecture.md#verification) compiles each Document
header with only the Core headers available, in C99, C11, C17, C23 and C++17.
It compiles the [example](#example) the same way in C99 and C++17, and
checks every declared function signature against the
[Document inventory](../tests/baselines/v0.2.0/document.h). `abi-layout`
checks the same signatures, the callback types, the new result values and
the record layouts on x86 and x64. `CoreResult` checks the categories and
messages of `OPENTLV_ERR_ALLOCATION` and `OPENTLV_ERR_LIMIT` in C and C++17. In C99
the check also compiles the Document sources with public headers and without
private IO sources.

The `document` CTest suite checks creation, destruction and the revision
through the public functions, with the default allocator and a counting
allocator. A failed allocation leaves the output unchanged and allocates
nothing. Destruction releases every block exactly once with its requested
size, including trees 1,000 nodes deep and wide. Storage tests use a C99
fixture that links nodes with the internal helpers. They check owned copies
of tags and payloads in the single block that this implementation allocates
for each node, sibling order, and the encoded sizes kept for every ancestor
and the document. Releasing an unlinked subtree among siblings leaves every
surviving node's links unchanged.

Navigation tests build trees through the same fixture and read them
through the public functions, using the fixture only to compare views and
links with the private records. They walk roots and children forward and
backward, including empty documents, primitive and empty constructed
nodes, and trees 1,000 nodes deep and wide. They find duplicate tags in
order without descending into grandchildren, and compare every tag byte.
Element views point into the node's own block and stay unchanged while
other nodes are added and released. Each argument and handle error, and
its precedence, preserves the output. Reading every node, including
failing reads, makes no allocator call and leaves the links, counts and
revision unchanged.

Editing tests insert, erase and replace roots and nested nodes through the
public functions and check the order, parents, kinds and owned bytes with
navigation. They recompute every encoded size and the node count after
each edit. Insertion copies bytes borrowed from the caller, from another
node and, in a replacement, from the replaced node. Erasing and replacing
release exactly the blocks of the removed subtree, erasing without
allocating or classifying, and keep the handles and views of every other
node. Each
argument, element, classifier, depth, length, node and size error is
checked in the documented order, including boundaries at the length field
and at `SIZE_MAX`, and replacements are checked as if the old subtree had
been removed. A failed edit, including a failed allocation at each step of
an editing sequence, preserves the tree, every view, the counts, the
revision, the outstanding blocks and the handle output. Trees 1,000 nodes
deep and wide are edited without recursion.

The `DocumentModel` integration tests compare the implementation with an
independent [reference model](../tests/integration/document_model.hpp). The
model keeps the tree in vectors, recomputes every encoded size from its
nodes and predicts the result of each edit and lookup in the documented
order. Seeded edit sequences use four formats and limits from zero to
unlimited. They insert, erase and replace nodes with duplicate tags, bytes
borrowed from other nodes and from the replaced node, malformed elements,
misbehaving classifier tags, and payloads that fill the outermost length
field or `max_size` exactly or exceed it by one byte. Before each insertion
or replacement that the model accepts, the test fails the edit's first
allocation request, then its second, until the edit completes, so every
allocation point fails once. After each call, the public reads must match
the model: the order in both directions, parents, kinds, the owned bytes
at unchanged addresses, every lookup of each duplicate tag, the revision
and one distinct handle per node. A failed call keeps the outstanding
blocks and the output, and calls the classifier only when the failure
follows classification. Calls with a handle of another document change
neither document. The tests never use a handle after the model has
invalidated it. A chain of 2,000 constructed nodes and 2,000 siblings are
built and edited with the same allocation failures and compared with the
model after each phase. In every test, erasing every root leaves only the
document's own storage.

The [allocation probe](testing.md#heap-allocation-and-binary-size) checks
that reads never reach the C allocators and that a caller's allocator
receives every allocation from creation to destruction. The
[Document benchmark](testing.md#document-workloads) records the time per
node of building, reading and editing trees and the bytes each document
requests.
