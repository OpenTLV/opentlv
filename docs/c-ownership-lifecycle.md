# C ownership and lifecycle contracts

The C API distinguishes borrowed storage, caller-owned objects, and objects
whose storage is owned by the library. The contract is allocation-conscious:
Core and IO do not impose heap allocation, while Document may allocate and
always discloses the responsibility for cleanup. C++17 wrappers follow the
same storage and lifetime rules unless this page explicitly describes a
wrapper-only restriction.

## Storage ownership

| Kind | Owner | Lifetime |
| --- | --- | --- |
| Borrowed view | Caller | Keep the backing bytes and address unchanged through the last use of every descriptor or copy. |
| Caller-owned object | Caller | `init` only initializes caller storage. The caller releases or reuses that storage; the library never releases it. |
| Library-owned object | Library through a `create` call | The caller holds an opaque pointer and must pair a successful `create` with `destroy`. |
| Document-owned view | Document | Keep it only until the viewed node is invalidated or the Document is destroyed. |
| Callback context | Caller | It must remain alive until every document or cursor that copied or refers to it is released. |

Core and IO allocate no heap memory. Flat readers and writers, Tree Reader
and Tree Writer frames, fixed-format records, diagnostics and descriptors
do not acquire a resource that requires `deinit`. Document allocates node
and control storage according to the allocator selected at creation.

### Views and copies

`opentlv_tag_t`, `opentlv_length_t`, `opentlv_value_t`, and
`opentlv_element_t` are shallow descriptors. Copying them copies pointers
and counts, not backing bytes. The source descriptor may go out of scope,
but its backing bytes must remain readable and at the same address while
any view is in use. The caller also owns writable buffer storage: a writer
does not copy the buffer into another allocation and does not release it.

A successful read publishes only a view into input. Advancing or destroying
the reader does not invalidate an earlier element because the backing bytes
remain caller-owned. A successful mutation of a Document returns only
handles and Document-owned views; caller input is copied instead.

An element view from `opentlv_document_element` borrows the node's owned tag
and payload. Erasing or replacing the node, or erasing or replacing one of
its ancestors, invalidates the view. Destroying the Document invalidates every
Document view. Edits elsewhere in the tree do not invalidate a surviving
node's view. The caller must not write through that view.

## Initialization and cleanup

Use `init` for objects that occupy caller-provided storage and do not
acquire heap resources. `init` copies configuration, borrows storage and
sets a cursor position to its initial value. It is transactional: on
failure, the previous object, including its format, buffer and position,
is unchanged.

An initialized object needs no `deinit` unless it acquired a resource with
`init`. None of the current public Core or IO `init` functions acquires
library-owned storage, so no public `deinit` function exists. The caller
must keep the borrowed input or output and any workspace alive, and must
not deallocate or reuse it while the cursor remains in use. C++ cursors
additionally disable copy or move where that could alias caller-owned
workspaces; see [C++ ownership and lifetimes](cpp-api.md#ownership-and-lifetimes).

Use `create` for an opaque object whose storage is allocated by the library.
The only current public `create` families are Document and its builder.
On success, the caller owns exactly one pointer and must release it with
the matching `destroy` function:

```c
#include <opentlv/document/document.h>

static opentlv_result_t classify(void *context, const opentlv_tag_t *tag,
                                 opentlv_kind_t *kind)
{
    (void)context;
    (void)tag;
    *kind = OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int create_document(void)
{
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
        {classify, NULL},
        NULL,
        4,
        64,
        255,
        0
    };
    opentlv_document_t *document = NULL;
    opentlv_result_t result = opentlv_document_create(&options, &document);
    if (result == OPENTLV_OK) {
        /* use document */
        opentlv_document_destroy(document);
    }
    return result == OPENTLV_OK ? 0 : 1;
}
```

`destroy` is never required after a failed `create` because no object is
published and no block remains allocated. A null Document or builder
argument is ignored. Destruction invalidates handles and views and cannot
fail. It releases each owned node and calls `allocator.release` for every
block, including the Document or builder record. The allocator context
must therefore remain valid until `destroy` returns. Destruction never calls
the classifier. The caller must not destroy the same pointer twice or use
it after destruction.

## Copy and transfer semantics

| API family | Copy behavior | Resource ownership |
| --- | --- | --- |
| Core and element descriptors | A C or C++ descriptor copy is shallow and borrows the backing bytes. | No resource to release. |
| Flat reader | A C copy advances independently over the same input. | Both copies borrow the same input. |
| Flat writer | A C copy advances independently and shares the destination. | Both copies borrow the same output; do not write independently from the same position. |
| Tree Reader/Writer | C copies share the caller-owned workspace and are unsafe for independent use after copying. C++ objects disable copy and move. | The caller owns input, output and frame storage. |
| Document | The opaque pointer is not a copyable C value. Edits copy bytes into Document storage. | `destroy` releases the Document and all of its nodes. |
| Builder | The opaque pointer is not a copyable C value. | `destroy` cancels the build and releases unfinished storage; a published Document is independent. |

No public C API currently makes an independently allocated copy of a Document
or builder. There is no `copy` operation for those types. A C++ owner may
only copy or move it if a future wrapper contract explicitly defines the
Document copy operation and allocation behavior. Until then, owners move
exclusively or borrow.

Ownership transfer occurs only for storage explicitly documented as output
ownership: `opentlv_document_create`, `opentlv_document_parse`, and
`opentlv_document_builder_finish` publish caller-owned Documents.
`opentlv_document_builder_finish` removes that Document from the builder,
so destroying the builder does not destroy the published Document.
Successful parse and finish calls transfer one complete Document. End and
error calls preserve outputs and transfer nothing.

## Failure cleanup and failure state

Every fallible object operation has a documented failure state:

- `init` preserves the previous object on failure.
- `create` leaves `*object` unchanged and releases all blocks allocated by
  the failed call.
- Reader and writer operations preserve their cursor, committed output and
  borrowed views on end or error except for the explicitly documented
  short-write or truncation counters and diagnostics.
- Document edits are transactional: failure leaves the tree, handles,
  borrowed views and revision unchanged and releases every temporary block.
- Parse and builder operations publish no Document on failure and clean up
  every block allocated by the call. A builder failure leaves the unfinished
  builder unchanged and can be cancelled with `destroy`.
- `opentlv_fixed_length_read` sets `*consumed` to the available prefix on
  truncation and preserves `*length`.
- `opentlv_element_write` and `opentlv_document_encode` set `*written` to the
  full required size on short capacity. Other failures preserve `*written`
  unless the operation explicitly documents a more specific result.
- A Tree Reader workspace passed to `opentlv_document_parse` has unspecified
  contents after the call, including failure.

Callbacks are subject to reentrancy and lifetime constraints, not cleanup
routines. If `allocate` returns null, the Document operation returns
`OPENTLV_ERR_ALLOCATION` without retrying that request or falling back to a
different allocator; how the callback itself obtains memory is the caller's
choice. The allocator callback must not call the Document that invoked it.
A classifier must not call the Tree Reader or Tree Writer that invoked it,
or the Document or builder that invoked it. Document callbacks must return
normally: leaving one with `longjmp` or an exception is undefined behavior.
C++ adapters must catch exceptions at the callback boundary.

The caller is responsible for cleanup of caller-provided storage and for
not using a view after backing storage is mutated or released. The library
is responsible for cleanup of every block it obtains after a failed call
and for releasing all owned blocks during `destroy`.

## API audit

This table records the existing public C families against the lifecycle
vocabulary. “No acquisition” means the API borrows or stores data inline
and therefore has no `deinit`; “none” means no compatibility deviation.

| API family | Storage | Copy semantics | Failure cleanup | Compatibility |
| --- | --- | --- | --- | --- |
| Core descriptors and size operations | Caller storage; no heap allocation | Shallow descriptors; copies borrow bytes | Outputs are transactional; no cleanup | None |
| Length-field operations | Caller storage; no heap allocation | No object copy | Truncated read sets consumed to available input; argument errors preserve both outputs | None |
| Flat Reader | Caller input and inline cursor | C copies advance independently | `init` and reads preserve state on failure | None |
| Flat Writer | Caller output and inline cursor | C copies share output and advance independently | `init` and writes preserve state and committed bytes; short element writes set written to required size | None |
| Tree Reader/Writer | Caller input/output, inline cursor and frame workspace | C copies share the workspace; C++ objects disable copy/move | `init` and operations preserve state and output | C++ copy/move is intentionally disabled |
| Document | Library-owned nodes and record; caller-selected allocator | Opaque pointer; no C copy operation | Failed edits preserve state and release temporary blocks; destroy releases every block and calls allocator.release | None |
| Document parse | Library-owned result; caller input and workspace | Copies input bytes into nodes | Failure publishes no Document, releases every block and leaves workspace contents unspecified | None |
| Document encode | Caller output and workspace | Reads Document-owned nodes | Short capacity sets written to required size; other failures preserve written and leave output bytes unchanged | None |
| Builder | Library-owned unfinished Document | Opaque pointer; no C copy operation | Failed adds preserve state; destroy cancels and releases unfinished storage and calls allocator.release | None |

The audit found no existing C API that acquires caller-visible storage
without an explicit matching contract. Existing APIs that lack `deinit` do
not need it because they acquire no library resource. A future C++ owner
wrapper is outside this C API inventory: it would need a separate RAII,
move and destruction contract and must not be inferred from the C opaque
pointers. Any future C acquisition must define its initialization, cleanup
and failure behavior before export.

## Examples

These examples show the ownership boundaries rather than a complete error
handling policy.

### Borrowed input

```c
#include <opentlv/io/reader/reader.h>
#include <stddef.h>
#include <stdint.h>

int read_first_element(void)
{
    const uint8_t wire[] = {0x10, 0x01, 0xAB};
    const opentlv_fixed_format_t format =
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_reader_t reader;
    opentlv_element_t element;

    if (opentlv_reader_init(&reader, wire, sizeof wire, &format) != OPENTLV_OK) {
        return 1;
    }
    if (opentlv_reader_next(&reader, &element) != OPENTLV_OK) {
        return 1;
    }
    /* element borrows wire[0..wire_size). */
    return element.tag.data == wire &&
                   element.tag.size == 1 &&
                   element.value.data == wire + 2 &&
                   element.value.size == 1
               ? 0
               : 1;
}
```

### Library-owned Document

```c
#include <opentlv/document/document.h>

static opentlv_result_t classify(void *context, const opentlv_tag_t *tag,
                                 opentlv_kind_t *kind)
{
    (void)context;
    (void)tag;
    *kind = OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int main(void)
{
    opentlv_document_t *document = NULL;
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
        {classify, NULL},
        NULL,
        4,
        64,
        255,
        0
    };

    opentlv_result_t result = opentlv_document_create(&options, &document);
    if (result == OPENTLV_OK) {
        /* document owns all copied nodes and bytes. */
        opentlv_document_destroy(document);
    }
    return result == OPENTLV_OK ? 0 : 1;
}
```
