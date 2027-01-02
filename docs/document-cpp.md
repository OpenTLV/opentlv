# Document C++17 facade contract

The header `<opentlv/document/document.hpp>` exposes one owner,
`opentlv::document`, and two borrowed node types, `opentlv::document_node`
and `opentlv::const_document_node`. All three belong to the flat
`opentlv` namespace. Link `OpenTLV::document` from the source build or
the [installed package](cmake-integration.md#use-document-from-an-installed-package).
The owner supports creation, parsing, navigation, metadata access, ordered edits
and serialization of a whole document or a selected subtree.

## Generic formats

The move-only `opentlv::document` owner accepts
`opentlv_document_format_options_t` in `create_format` and the generic `parse` overload.
Initialize the format member from `opentlv::format::native()`. Generic parse
and wire-backed edits take a pointer and a count of `opentlv_read_frame_t`.
Use `source_span` to read the presence and original extent of an imported node.

The `requirements`, `measure` and `encode` overloads take a destination
format pointer. Pass null to select home. Scratch counts and types follow
the [generic destination contract](document-encode.md#generic-destinations).

## Acquiring and replacing a document

| Member of `document` | Effect |
| --- | --- |
| `document() noexcept` | Starts disengaged and allocates nothing. |
| `explicit operator bool() const noexcept` | True while the owner holds a document, including a document with zero roots. |
| `static result create(const opentlv_document_options_t& options, document& out)` | Calls `opentlv_document_create` to acquire a tree with zero roots. |
| `static result parse(const opentlv_document_options_t& options, byte_view input, frame_workspace frames, document& out)` | Calls `opentlv_document_parse` to open a complete Fixed TLV buffer. Empty input creates a live tree with zero roots. |
| `document(document&&) noexcept`, `document& operator=(document&&) noexcept` | Transfer the opaque C pointer. The source becomes disengaged. Self-move assignment preserves the tree. Both copy operations are deleted. |
| `~document() noexcept` | Calls `opentlv_document_destroy` for the held resource. |

Every function returning `result` on this page is `OPENTLV_NODISCARD`
and `noexcept`. Both factories acquire into a local C pointer. Only after
success do they release the previous contents of `out` and install the new
tree at revision zero. Either factory can reuse a moved-from owner.
An instance operation that needs a tree returns `result::invalid_arg` on
a disengaged owner and preserves its outputs. Parsing is the buffer-opening
operation. The caller supplies any file or stream IO.

The C options record specifies the format, classifier, allocator, limits
and source-location flag. C++ callers can use `to_c(format)` and
`to_c(classifier)` for its first two fields. C copies the settings and
allocator callbacks, including their context pointers. Moving the document
preserves those pointers. Moving the classifier policy or a custom
allocator's context object to new storage leaves the callback pointing at
the original object. Keep each object alive and usable at its original
address through document destruction, including the allocator's final
release call. Callbacks must contain any exceptions before
returning to C. Parse borrows the input and disjoint scratch frames only
for the call. The document owns its tags and primitive payloads.
See the [C options and limits](document.md#creating-a-document) and
[import contract](document-import.md).

In this example the local policy classifies every tag as primitive. It is
declared before the owner, so it remains alive throughout parsing and is
destroyed after the document. The null allocator selects the default.

```cpp
#include <opentlv/document/document.hpp>

opentlv::result check_flat_input(opentlv::byte_view input) noexcept
{
    const auto policy = [](opentlv::tag_view, opentlv::kind& role) noexcept {
        role = opentlv::kind::primitive;
        return opentlv::result::ok;
    };
    const opentlv_document_options_t options{
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, opentlv::to_c(opentlv::classifier{policy}),
        nullptr, 0, 64, 1024, 0};
    opentlv::document doc;
    return opentlv::document::parse(options, input, {}, doc);
}
```

## Traversal, lookup and node access

A node handle is a trivially copyable descriptor of a C node identity.
Default construction produces a null handle. Explicit conversion to
`bool` tests presence. Equality compares live node identities or null
sentinels. A `document_node` converts implicitly to `const_document_node`
in one direction. Only a mutable owner can issue a mutable handle or
perform an edit. Both handle types expose read-only tag and value bytes.
Obtaining a handle or element view allocates nothing and copies no bytes
from the node.

The public traversal members of `document` have these signatures.

```cpp
OPENTLV_NODISCARD result first_child(document_node parent, document_node& out) noexcept;
OPENTLV_NODISCARD result first_child(const_document_node parent, const_document_node& out) const noexcept;

OPENTLV_NODISCARD result last_child(document_node parent, document_node& out) noexcept;
OPENTLV_NODISCARD result last_child(const_document_node parent, const_document_node& out) const noexcept;

OPENTLV_NODISCARD result next_sibling(document_node node, document_node& out) noexcept;
OPENTLV_NODISCARD result next_sibling(const_document_node node, const_document_node& out) const noexcept;

OPENTLV_NODISCARD result prev_sibling(document_node node, document_node& out) noexcept;
OPENTLV_NODISCARD result prev_sibling(const_document_node node, const_document_node& out) const noexcept;

OPENTLV_NODISCARD result parent(document_node node, document_node& out) noexcept;
OPENTLV_NODISCARD result parent(const_document_node node, const_document_node& out) const noexcept;

OPENTLV_NODISCARD result find_child(document_node parent, document_node after,
                                    tag_view tag, document_node& out) noexcept;
OPENTLV_NODISCARD result find_child(const_document_node parent, const_document_node after,
                                    tag_view tag, const_document_node& out) const noexcept;
```

Either owner can call the const overload. The output must be a writable
lvalue of the exact handle type.

| Owner | Input node handles | `document_node& out` | `const_document_node& out` |
| --- | --- | --- | --- |
| `document&` | All are `document_node` | Non-const overload | Const overload |
| `document&` | At least one is `const_document_node` | Ill-formed | Const overload |
| `const document&` | Any combination | Ill-formed | Const overload |

For `find_child` the rule applies to both `parent` and `after`, including
mixed handle types. A bare `{}` can initialize either input type, so
`doc.first_child({}, out)` selects the overload by owner and output type.
A typed null handle follows the same rule as any other handle of its type.

| Member | C function | Successful output |
| --- | --- | --- |
| `first_child`, `last_child` | `opentlv_document_first_child`, `opentlv_document_last_child` | First or last direct child in insertion order. Pass `{}` as parent for roots. A primitive parent has no children. |
| `next_sibling`, `prev_sibling` | `opentlv_document_next_sibling`, `opentlv_document_prev_sibling` | Adjacent child of the same parent, or adjacent root. |
| `parent` | `opentlv_document_parent` | Containing node, or null for a root. |
| `find_child` | `opentlv_document_find_child` | First matching direct child after the supplied sibling. Null `after` starts the search. Reuse the match as `after` to visit duplicate tags in order. |

All four rows return `result::ok` and a null handle for an absent result.
A live node from another tree or an `after` outside the selected sibling
sequence gives `invalid_arg`. A null required node gives `null_arg`.
An incorrect lookup tag width gives `invalid_tag_size`. C determines
validation order. On any failure the output retains its previous value.
Input handles are passed by value, so `doc.next_sibling(node, node)`
can advance in place. These checked steps provide bidirectional iteration.
The current node is the traversal position and follows the handle lifetime
rules below.

| Read-only member (returns `result`) | C function | Successful output |
| --- | --- | --- |
| `revision(std::uint64_t& out) const` | `opentlv_document_revision` | Successful edit count modulo 2⁶⁴. |
| `kind(const_document_node node, opentlv::kind& out) const` | `opentlv_document_kind` | Kind assigned by the classifier at insertion. |
| `element(const_document_node node, element_view& out) const` | `opentlv_document_element` | Borrowed tag and primitive payload. A constructed node has a null, zero-length value. |
| `source_location(const_document_node node, opentlv_document_source_location_t& out) const` | `opentlv_document_source_location` | Original input offset and encoded size, both zero for an unlocated node. |

## Editing and encoding

Each edit is a non-const `document` member returning `result`. In the
signatures below, `N` means `document_node`. A null `parent` selects
the roots. A null `before` appends. A supplied `before` must belong to
that sequence. Each optional output receives the new node on success.

| Edit signature | C function | Input |
| --- | --- | --- |
| `insert(N parent, N before, const element_view& element, N* out = nullptr)` | `opentlv_document_insert` | Tag and primitive payload, or a constructed tag with empty value. |
| `replace(N node, const element_view& element, N* out = nullptr)` | `opentlv_document_replace` | Same as insert. Replaces the subtree at its original position. |
| `erase(N node)` | `opentlv_document_erase` | Removes the node and descendants. |
| `insert_constructed(N parent, N before, const element_view& element, frame_workspace frames, N* out = nullptr)` | `opentlv_document_insert_constructed` | Constructed tag with children encoded in its value. |
| `replace_constructed(N node, const element_view& element, frame_workspace frames, N* out = nullptr)` | `opentlv_document_replace_constructed` | Constructed replacement with encoded children. |
| `insert_subtree(N parent, N before, byte_view input, frame_workspace frames, N* out = nullptr)` | `opentlv_document_insert_subtree` | Exactly one encoded element, including its descendants. |

C validates the position, classifies the tag and checks the limits for
insertions and replacements. Input may borrow bytes of the subtree being
replaced. C copies the input it needs before releasing that subtree.
A successful edit increments the revision once. Failure preserves the tree,
revision, handles, views and optional output, including on malformed input
or allocation failure. The [wire edit contract](document-import.md#editing-from-wire)
specifies frame capacity and disjoint scratch storage for each operation.

| Read-only member (returns `result`) | C function |
| --- | --- |
| `measure(const_document_node node, const fixed_format& format, std::size_t& size) const` | `opentlv_document_measure` |
| `encode(const_document_node node, const fixed_format& format, mutable_byte_view output, frame_workspace frames, std::size_t& written) const` | `opentlv_document_encode` |

Pass `{}` as the node for the complete document, or a live node for just
its subtree. The destination format must have the document's tag width
and may select another length width or byte order. Failed measurement
preserves `size`. Encoding sets `written` to the encoded size on success
or the required size on `buffer_too_short`. Other failures preserve the
count. All failures preserve destination bytes. Output, frames and document
storage must be disjoint. Workspace contents after the call are unspecified.
See the [C encoding contract](document-encode.md).

The facade forwards results from the C operations, including classifier
rejections and allocation errors. Document supplies result codes alone.
For byte-level diagnostics during event import, C++ callers can use the
Tree Reader and feed its events to the existing C builder. Incremental
construction and publication through `opentlv_document_builder_finish`
remain in the [C builder API](document-import.md). The facade delegates all
storage, classification, parsing and serialization to Document and its
Core and IO dependencies.

## Ownership and invalidation

The last column names cases in the [`CppDocument` test suite](../tests/document/cpp_document_test.cpp).

| Operation | Effect on owners, traversal positions and borrowed bytes | Test case |
| --- | --- | --- |
| Move construction | The destination owns the same tree. All source handles, positions and views survive. Continue traversal through the destination. | `MovesTransferBorrowsAndReleaseEachTreeOnce` |
| Move assignment | All borrows of a distinct destination's prior tree expire. Source borrows follow the transferred tree. Moving from a disengaged source leaves the destination disengaged. Self-move preserves the tree. | `MovesTransferBorrowsAndReleaseEachTreeOnce`, `DistinguishesDisengagedFromEmptyAndCanReuseMovedFromOwner` |
| Insert, including a wire-backed insert | Existing nodes, positions and byte views survive. A subsequent sibling step sees the new order. | `TraversalResumesAtSurvivingSiblingsAcrossSubtreeEdits` |
| Erase a node or replace it, including a constructed replacement | Every handle, position and view into the removed subtree expires. Ancestors and unrelated nodes survive. Replacement produces a fresh identity even if storage is reused. | `TraversalResumesAtSurvivingSiblingsAcrossSubtreeEdits` |
| Successfully create or parse into an engaged owner | The previous tree is destroyed. All its borrows expire. Reacquire nodes from the new tree, even when parsing identical bytes. | `ReacquiresNodesAfterParsingIdenticalBytesIntoAnEngagedOwner` |
| Failed acquisition, parse or edit | The previous owner state and all existing borrows survive. | `EachFailedAllocationPreservesTheTreeAndBorrowedBytes`, `FailedAcquisitionPreservesOwnerNodesAndViews`, `RejectedEditsPreserveRevisionHandlesViewsAndWire` |
| Read, measure or encode | Tree, revision, handles and views survive on every return. | `FailedReadsPreserveOutputsAndLookupExhaustionClearsMatch`, `EncodeReportsRequiredCapacityAndPreservesOutputOnFailure` |
| Owner destruction | All borrows of the held tree expire. Destruction of a moved-from owner has no effect on the transferred tree. | `MovesTransferBorrowsAndReleaseEachTreeOnce` |

Before erasing the current node during traversal, save its next sibling
while both are live. After success, resume with the saved sibling. After
replacement, use the returned replacement or reacquire the position through
a surviving parent. An expired descriptor can be discarded or overwritten.
Testing it for presence, comparing it, reading its bytes or passing it to
an operation is outside the contract. The caller tracks the invalidating
operation. Neither a revision check nor pointer equality establishes
liveness. These rules require no handle registry, generation or shared
ownership. See the [C identity rules](document.md#handles-identity-and-revision).

The same boundary applies to a borrowed C node pointer after its storage
is released. Tests observe release through the allocator and continue from
a surviving or newly acquired node. An operation on an expired pointer or
handle has no supported result to check.

For example, this traversal erases each root and
its descendants. The next root survives the edit. At the last root,
`next_sibling` returns `result::ok` and stores a null handle in `next`.
After a successful erase, assigning that handle to `current` ends the loop
with `status == result::ok`. An empty tree ends the same way on the first
lookup. `result::end` is the reader's end-of-input result.

```cpp
opentlv::result erase_roots(opentlv::document& doc) noexcept
{
    opentlv::document_node current;
    auto status = doc.first_child({}, current);
    while (status == opentlv::result::ok && current) {
        opentlv::document_node next;
        status = doc.next_sibling(current, next);
        if (status != opentlv::result::ok) {
            return status;
        }
        status = doc.erase(current);
        if (status != opentlv::result::ok) {
            return status;
        }
        current = next;
    }
    return status;
}
```

## Implementation and verification

The [C navigation and editing tests](../tests/document/) establish the
underlying order, identity and failure behavior. The [wire integration
tests](../tests/integration/document_wire_test.cpp) check literal encodings,
source locations and rollback.

| Task | Dependency and verification boundary |
| --- | --- |
| [#182](https://github.com/OpenTLV/opentlv/issues/182) | The [C++17 document tests](../tests/document/cpp_document_test.cpp) check move-only ownership, factory rollback, allocator cleanup, one-way const conversion, and ordered traversal and metadata against C. The [public header check](../tests/check_public_api.py) compiles the acquisition example with exceptions disabled. |
| [#183](https://github.com/OpenTLV/opentlv/issues/183) | The [C++17 document tests](../tests/document/cpp_document_test.cpp) compare ordered edits, revisions, sizes and encoded bytes with C99 and literal wire vectors. They check rollback on malformed input and allocation failure, and retry encoding with the reported capacity. |
| [#184](https://github.com/OpenTLV/opentlv/issues/184) | The invalidation matrix identifies the deterministic tests. Separate counting allocators track the transferred and displaced trees. Allocation failures exercise both factories and all allocating edits, checking output handles, byte views, revision, wire bytes and outstanding blocks. |
| [#185](https://github.com/OpenTLV/opentlv/issues/185) | The [package checks](../tests/check_cmake_package.py) build and run isolated C99 and C++17 Document consumers with static and shared targets and verify the link interfaces of all three modules. |
| [#186](https://github.com/OpenTLV/opentlv/issues/186) | The package check runs the [C99 erase example](../examples/document.c) and [C++17 replacement example](../examples/document.cpp) against the relocated installation and compares their encoded bytes with the README. |

The lifetime validation run used Clang 21.1.8 on Linux x86-64 in Debug
mode. All 428 CTest cases passed, including all 12 `CppDocument` cases,
with AddressSanitizer, leak detection and UndefinedBehaviorSanitizer enabled.
The [sanitizer test procedure](testing.md#sanitizers) builds both the C
library and its C++ callers with instrumentation.
