# C++17 API conventions and module contracts

C++17 is the only officially supported C++ language mode. C++11 and C++14
are unsupported, and newer modes are outside the required test matrix.
Include `<opentlv/tlv.hpp>` for the types and functions, the flat and
tree readers and writers in the `opentlv` namespace, and the public C
declarations. C++17 callers can also use the C99 implementation directly
through `<opentlv/tlv.h>` or individual `.h` headers.

The [reader](../examples/read.cpp) and [writer](../examples/write.cpp)
examples use the same seven-byte record. The [tree example](../examples/tree.cpp)
writes a nested element and reads its events back. Follow the
[build instructions](../README.md#run-the-examples) to run them.

## Using Fixed TLV from C++17

A `fixed_format` owns two settings. Its `identifier` is a `fixed_identifier`
whose `size` is the number of opaque tag bytes (at least one). Its `length`
is a `fixed_length` whose `size` is 1 through 8 bytes and whose `order` is
`byte_order::big_endian` or `byte_order::little_endian`. Set both before use.
The default widths are zero and the default order is `byte_order::unknown`.

`header_size(format, size)` writes the sum of the field widths to a
`std::size_t`. `element_size(format, element, size)` measures the complete
encoding without reading its bytes. A nonempty tag or payload with a null
pointer returns `null_arg`. A mismatched tag width returns `invalid_tag_size`.
For a valid tag and nonnull payload, a count above `SIZE_MAX` returns
`native_size`. A representable count that exceeds the length field returns
`invalid_length`.
Both sizing operations return `invalid_arg` for invalid format settings and
`overflow` if the sum of the sizes exceeds `SIZE_MAX`. On any failure, they
preserve `size`.

```cpp
#include <opentlv/core/formats/fixed.hpp>


int main()
{
    const std::uint8_t tag[] = {0xa5};
    const std::uint8_t payload[] = {0x10, 0x20, 0x30};
    const opentlv::fixed_format format{{1}, {2, opentlv::byte_order::big_endian}};
    const opentlv::element_view element{{tag, sizeof tag}, {payload, sizeof payload}};
    std::size_t required{};
    const auto status = opentlv::element_size(format, element, required);
    return status == opentlv::result::ok && required == 6 ? 0 : 1;
}
```

### Converting a length field

Use `read_length(field, input, length, consumed)` to decode the first
`field.size` bytes of a `length_view`. On success, `length` receives the
64-bit logical count and `consumed` the field width. Give the two outputs
separate storage. On `truncated`, `consumed` receives the available input
size and `length` keeps its value. Argument errors preserve both outputs.

`write_length(field, length, output, written)` encodes the count into a
`mutable_byte_view` and sets `written` to the field width. Extra destination
bytes retain their values. A null, zero-size destination (`{}`) queries the
width for that count. A nonnull destination shorter than the field returns
`buffer_too_short` for a valid field and count. A count too large for the
width returns `invalid_length`. All errors preserve both the bytes and
`written`, which must occupy separate storage. Both field operations return
`invalid_arg` for an invalid width or order and `null_arg` for a null buffer
with a nonzero extent. See the [Fixed TLV wire layout](fixed-tlv.md).

## Reading elements

Include `<opentlv/io/reader/reader.hpp>` and link `OpenTLV::io`. For a
one-shot read, pass the format, the input byte view and two outputs as in
this example.

```cpp
#include <opentlv/io/reader/reader.hpp>


int main()
{
    const std::uint8_t wire[] = {0xa5, 0x01, 0x10, 0xb6, 0x00};
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    opentlv::element_view element;
    std::size_t consumed{};
    const auto status = opentlv::read(format, {wire, sizeof wire}, element, consumed);
    if (status != opentlv::result::ok || consumed != 3) {
        return 1;
    }
    const bool tag_matches = element.tag.data == wire && element.tag.size == 1;
    const bool value_matches = element.value.data == wire + 2 && element.value.size == 1;
    return tag_matches && value_matches ? 0 : 1;
}
```

Here `status` is `opentlv::result::ok`, the tag and value point to `wire[0]`
and `wire[2]`, and `consumed` is 3. An empty value points just past its
header. With a valid format, empty input returns `opentlv::result::end`.
A partial tag, length or value returns
`opentlv::result::truncated`. Both outputs retain their values on end or error.

For a stream, construct an `opentlv::reader` and check that
`reader.init(format, input)` succeeds. Initialization copies the format,
borrows the input and sets the byte position to zero. A failed initialization
preserves the previous cursor. `reader.format()` returns the saved format
by value. To reuse it, call `reader.init(reader.format(), new_input)`.

Loop while `reader.next(element)` returns `opentlv::result::ok`. On each
success, `reader.position()` gives the offset immediately past the element.
At `opentlv::result::end` or on error, the element and position keep their
previous values. Cursor copies advance independently. A returned element
remains usable after the reader advances or goes out of scope. Keep the input
bytes alive, unchanged and at the same address through the last use of any view.
See the [runnable reader example](../examples/read.cpp).

To locate a truncated field, pass a pointer to a `opentlv::diagnostic` as the
last argument to `read` or `next`. Its `field` identifies the tag, length or
value, and `required` and `available` give the byte counts for that field.
The field's `offset` is relative to the supplied input for `read` and to the
start of the stream for `next`. Both operations refresh the diagnostic on
every call, including success and end. Give the element, consumed count and
optional diagnostic separate storage outside the input bytes and the reader.

When a reader or writer calls C, it passes a null pointer if the caller
omits the diagnostic. Otherwise the C function fills all five fields and
the wrapper converts them to the C++ record.

## Writing elements

Include `<opentlv/io/writer/writer.hpp>` and link `OpenTLV::io`.
`opentlv::write(format, output, element, written)` encodes one element
into a `opentlv::mutable_byte_view`. On `opentlv::result::ok`, the first
`written` bytes contain the tag, encoded length and value. On
`buffer_too_short`, `written` gives the exact capacity required, including
when `output` is `{nullptr, 0}`. Other errors preserve the count. Every
error preserves the destination. To measure before writing, call
`opentlv::element_size(format, element, size)`.

To append elements, construct an `opentlv::writer` and call
`writer.init(format, output)`. Success copies the format, borrows the
writable storage and sets the position to zero. Failed initialization
preserves the previous stream and position. `writer.format()` returns the
saved format by value. Each successful `writer.write(element)` advances
`writer.position()` by the encoded size. Before the first successful
`init`, the wrapper returns `invalid_arg` directly and, if requested, sets
the diagnostic to that result with `diagnostic_field::none` and zero counts and offset.
Any failed append preserves
the committed position and the entire buffer.

Both write operations accept a trailing `opentlv::diagnostic*`. On short
output, `diagnostic_field::element` identifies the whole element. Its `required`
count gives the encoded size and `available` gives the remaining capacity.
The offset is zero for the one-shot write and the current byte position for
an append. For both operations, keep the source bytes and descriptors
disjoint from the range being written. Store the cursor, count and diagnostic
separately from each other, the input descriptors and the buffers.

## Reading and writing nested elements

Include `<opentlv/io/reader/tree_reader.hpp>` or
`<opentlv/io/writer/tree_writer.hpp>` and link `OpenTLV::io`. The
`opentlv::tree_reader` and `opentlv::tree_writer` wrap the C99
[Tree Reader](structural-io.md#reading-nested-elements) and
[Tree Writer](structural-io.md#writing-nested-elements). They exchange the
same events and keep the same results, diagnostics and state on failure.
`<opentlv/core/structure.hpp>` declares the shared types in `opentlv`.

A `opentlv::classifier` refers to a caller's policy. Construct it from a
callable object that accepts `(opentlv::tag_view, opentlv::kind &)`, returns a
`opentlv::result` and is `noexcept`, such as a lambda or a function pointer
variable. The policy sets the kind and returns `opentlv::result::ok`, or returns
an error to reject the tag. Its result passes through unchanged, except that
`opentlv::result::end` becomes `invalid_arg`. A policy that returns `ok` without
setting `kind::primitive` or `kind::constructed` is also rejected with
`invalid_arg`. The classifier stores
only the policy's address. Keep the policy alive and at the same address
while any cursor initialized with it is in use. A temporary policy does not
compile. `opentlv::from_c` wraps an existing `opentlv_classifier_t`, and
`opentlv::classify(classifier, tag, kind)` calls `opentlv_classifier_classify` directly.

```cpp
const auto policy = [](opentlv::tag_view tag, opentlv::kind &role) noexcept {
    role = tag.data[0] == 0x20 ? opentlv::kind::constructed : opentlv::kind::primitive;
    return opentlv::result::ok;
};
const opentlv::classifier classifier{policy};
std::array<opentlv::frame, 4> frames{};
opentlv::tree_reader reader;
const auto status = reader.init(format, {wire, size}, classifier,
                                {frames.data(), frames.size()});
```

`opentlv::frame` is `opentlv_frame_t`. A `opentlv::frame_workspace` borrows the
caller's frames, and its size is the depth limit. The cursor maintains the
frames, so do not read or modify them while it uses the workspace. Each
cursor needs its own workspace.

After a successful `reader.init(format, input, classifier, workspace)`,
loop while `reader.next(event)` returns `opentlv::result::ok`. A `opentlv::event`
has a `kind` of `event_kind::begin`, `event_kind::element` or
`event_kind::end`, a `depth`, an input `offset` and a borrowed `element`.
End and errors preserve the event, position, depth and workspace.
`reader.skip()` moves to the end of the innermost open element, so the next
event is its `END`. `reader.position()`, `reader.depth()` and
`reader.format()` report the cursor state.

`writer.init(format, output, classifier, workspace)` starts an empty stream.
`writer.write(event)` uses only the kind and, for `begin` and `element`, the
element. Events from a `tree_reader` can be written directly. Before using
the output, check that `writer.finish()` returns `opentlv::result::ok`. It
returns `invalid_arg` while an element is open and changes nothing, so the
missing `END` events can still be written. `writer.position()` counts the
bytes written, including the reserved headers of open elements.

`next` and `write` accept a trailing `opentlv::diagnostic*` with the same
details as the C functions. Before the first successful `init`, `next`,
`write` and `finish` return `invalid_arg` without calling C, and a requested
diagnostic contains that result with `diagnostic_field::none` and zero counts.
`skip` returns `invalid_arg` because no element is open. The tree cursors
cannot be copied or moved. Each cursor needs exclusive use of its caller's frames.

## Headers, namespaces and linking

Every C++ declaration is in the `opentlv` namespace. The module
determines only the header location and the link target.

| Module | Public header location | Link target |
| --- | --- | --- |
| Core | `<opentlv/core/...>` | `OpenTLV::core` |
| IO | `<opentlv/io/reader/...>` and `<opentlv/io/writer/...>` | `OpenTLV::io` |
| Document | `<opentlv/document/document.hpp>` | `OpenTLV::document` |

Core owns byte views, element and format types, checked sizes, fixed-field
conversion, structural events and classification, results and diagnostics.
It can be used on its own. IO adds bounded one-shot and cursor reads and
writes and the tree cursors. It uses Core's types and links Core
transitively. Each reader and writer header can be included independently.
The umbrella includes all of them.

## Core types and sizes

The table lists the types in `opentlv` and the individual headers to
include beneath `opentlv/core/`. All byte pointers in views are read-only
except `mutable_byte_view::data`. The default byte views have a null pointer
and a zero count.

| Header | Public types | Contents |
| --- | --- | --- |
| `bytes.hpp` | `byte_view`, `mutable_byte_view` | `data` points to the start of an input or output buffer. `size` is its extent or capacity in bytes (`std::size_t`). |
| `tag.hpp` | `tag_view` | `data` and native `size` describe the tag bytes in wire order, including any leading zeros. |
| `length.hpp` | `length_view` | `data` and native `size` describe the encoded length bytes. |
| `value.hpp` | `value_view` | `data` points to the payload and `size` is its `logical_size` in bytes. |
| `element.hpp` | `element_view` | `tag` is a `tag_view` and `value` is a `value_view`. |
| `size.hpp` | `logical_size` | Unsigned 64-bit byte count (`opentlv_size_t`). |
| `endian.hpp` | `byte_order` | Wire order of the length field. Tag and payload bytes retain their order. |
| `field/fixed.hpp` | `fixed_identifier`, `fixed_length` | Tag width and length-field settings. |
| `formats/fixed.hpp` | `fixed_format` | Tag and length configurations for a stream. |
| `structure.hpp` | `kind`, `event_kind`, `event`, `frame`, `frame_workspace`, `classifier` | Tag classification, structural events and the caller-owned workspace of the tree cursors. |
| `result.hpp` | `result`, `result_category` | An operation's status and its classification. |
| `diagnostic.hpp` | `diagnostic_field`, `diagnostic` | The affected part of an element and byte-level IO details. |

Use `make_value_view(data, size, out)` to create a checked `value_view` or
`validate(value)` to check an existing one. Both return `null_arg` for a
null pointer with nonzero size and `native_size` if a nonnull view's count exceeds
`SIZE_MAX`. An empty view may have a null or nonnull pointer.
`make_value_view` preserves the supplied pointer on success and the previous
`out` on failure. Validation only inspects the descriptor. The caller
supplies at least `size` readable bytes when accessing a payload.

`size_to_native(count, out)` converts a `logical_size` to a `std::size_t`,
returning `native_size` if `count` exceeds `SIZE_MAX`. After success, check
the converted count against the available buffer extent before accessing bytes.
`size_add(a, b, out)` adds two logical counts, returning `overflow` if the
sum exceeds `UINT64_MAX`. Both operations preserve `out` on failure.

## Header conventions

Use `.hpp` for C++ headers and place them alongside the corresponding
`.h` interfaces, for example `<opentlv/core/formats/fixed.hpp>` for a
typed fixed format. Each header has its own `OPENTLV_…_HPP` guard, includes
the public declarations and standard headers it needs, and compiles as the
first include in a C++17 translation unit. Declare library names in
`namespace opentlv { /* declarations */ }`, and qualify names from other
namespaces.

The [naming conventions](../NAMING.md#c-identifiers-1) define the C++
names. Types, functions, members and scoped enumerators use lower-case
`snake_case`, and a C++ name drops the `opentlv_` root and `_t` suffix of
the C name it wraps. Borrowed byte descriptor names end in `_view` so a
caller can recognize their lifetime at a call site.

## Types and C interoperability

Implement wrappers inline in public C++ headers. Include the owning
module's public C headers at global scope and call the C implementation
for validation, checked arithmetic, decoding and encoding. A C-only build
continues to require only a C compiler. Both languages link the same
exported functions with C linkage. See the [public C API](architecture.md).

Use distinct types for tag, encoded length and payload views, and for
read-only and writable buffers. Use scoped enums for finite choices such
as byte order, result and diagnostic field. Use references for required
objects and a pointer for an optional output such as a diagnostic.
Native buffer extents and offsets use `std::size_t`. Logical payload sizes
retain the full range of `opentlv_size_t` (64 bits). Before indexing memory,
check both representability in `std::size_t` and the available buffer
extent.

`opentlv::to_c(x)` returns the corresponding C type by value, and
`opentlv::from_c(x)` returns the C++ type by value. Both are `constexpr`
and `noexcept`. The table lists every supported pair for mixed C/C++ callers.
Include the public header that defines the C++ type or the umbrella header.
Names in `opentlv::detail` and headers under a module's `detail/` directory
are internal to the wrappers.

| C++ type | C type |
| --- | --- |
| `tag_view` | `opentlv_tag_t` |
| `length_view` | `opentlv_length_t` |
| `value_view` | `opentlv_value_t` |
| `element_view` | `opentlv_element_t` |
| `byte_order` | `opentlv_byte_order_t` |
| `fixed_identifier` | `opentlv_fixed_identifier_t` |
| `fixed_length` | `opentlv_fixed_length_t` |
| `fixed_format` | `opentlv_fixed_format_t` |
| `result` | `opentlv_result_t` |
| `result_category` | `opentlv_result_category_t` |
| `diagnostic_field` | `opentlv_diagnostic_field_t` |
| `diagnostic` | `opentlv_diagnostic_t` |
| `kind` | `opentlv_kind_t` |
| `event_kind` | `opentlv_event_kind_t` |
| `event` | `opentlv_event_t` |
| `classifier` | `opentlv_classifier_t` |

For example, pass the addresses of `auto c_format = opentlv::to_c(format)`
and `auto c_element = opentlv::to_c(element)` to the C writer. Converted
views borrow the same backing bytes. Configuration and diagnostic conversions
copy each field. When converting byte order to C, any unsupported order
maps to `OPENTLV_BYTE_ORDER_UNKNOWN`. When converting byte order from C, the
numeric value is preserved.

Use native C objects at the call boundary to keep wrapper layout
independent of the C ABI. Add C and C++ entry points for new wire operations
together so both use the same implementation and produce the same bytes.

### Wrapper costs

The wrappers allocate no heap storage. Converting an element copies its two
pointers and two counts. Reads borrow both byte ranges from the input. Writes
copy the tag and payload once into the destination as part of C encoding.
The amount of wrapper work is independent of the payload length.

| Operation | Work at the C boundary |
| --- | --- |
| One-shot read or write | The wrapper builds a native format from the typed settings. A constant byte order can be folded at compile time. A runtime order must also handle unsupported values. A write supplies a native element descriptor. |
| Successful read or `make_value_view` | C fills a temporary native descriptor. The wrapper copies its fields to the typed output only on success, so end or failure preserves the caller's view. The temporary needs no initial contents. |
| Cursor operation | Each cursor stores its native cursor inline. Initialization converts the format once per stream. Subsequent calls use the stored format, and `position()` reads its offset. Each append checks initialization so a write before the first successful `init` returns `invalid_arg`. |
| Tree cursor operation | Initialization also copies the classifier's callback and context. Each event is converted to or from `opentlv_event_t` by copying its scalars and views. A policy object is called through a generated callback that converts the tag and kind. A classifier created with `from_c` calls the C callback directly. |
| Result and diagnostic | Returning a `opentlv::result` converts the C status code with an enum cast. Category and string lookups call the same C functions. An omitted diagnostic passes a null pointer. A supplied diagnostic requires conversion of its five output fields. |

The [optimized instruction counts](../tests/diagnostics/README.md#c17-wrapper-costs) compare
C99 and C++17 callers on the same inputs and show which of these operations
remain visible in a particular build.

## Ownership and lifetimes

Keep borrowed storage alive at a stable address through its last use. For
example, reallocating a vector invalidates every cursor and view into its old
storage. The C and C++ interfaces share the same rules for buffer overlap
and borrowed lifetimes. See the [Core and IO contract](architecture.md#ownership-contract)
and the [C ownership contract](c-ownership-lifecycle.md).

| Wrapper | What a copy or move does | Lifetime and cleanup |
| --- | --- | --- |
| Counts, enums, fixed-format settings, diagnostics and individual frames | Copies the fields by value. | Self-contained. A diagnostic can outlive the stream. |
| Byte, tag, length, value and element views, and structural events | Copies descriptors. Copies of a mutable view address the same destination. | Views borrow bytes. Read results can outlive the reader while their input remains valid and unchanged. |
| `classifier` and `frame_workspace` | Copies the callback and context pointers, or the frame pointer and count. | Keep the policy or C context alive while any cursor uses it. Each active tree cursor needs exclusive use of its frame storage. |
| `reader` | Copy and move copy the inline position and format. The cursors advance independently over the same input. | Destruction leaves the input with its caller. |
| `writer`, `tree_reader` and `tree_writer` | Copy and move are disabled. A shallow transfer would leave two cursors able to modify the same output or frames. | The caller supplies and releases storage. Check `tree_writer::finish()` to detect open containers before consuming the output. |

### Owning handles

Document and its builder expose opaque C handles. A C++ owner uses RAII
to pair each successful acquisition with exactly one call to the
matching C `destroy` function from a `noexcept` destructor or deleter.
Likewise, an owner of a resource acquired in caller storage would pair its
acquiring `init` with `deinit`. The current Core and IO cursors need no
such cleanup. Keep any allocator and classifier contexts alive through
destruction, including after moving the owner.

Allow ownership transfer only when it preserves the resource and its
borrows. For an opaque pointer, a nonthrowing move transfers the handle
and leaves the source empty and safe to destroy or reuse. Move assignment
also releases the destination's prior resource. Destruction or replacement
of a Document invalidates its node handles and views. Moving the owner
without destroying the Document preserves them.

The [Document C++17 facade contract](document-cpp.md) specifies how to
acquire a document, traverse roots and children, edit a subtree and encode
through its owner.

An owning type may support copying only if it can produce an independent
resource. Expose a fallible deep copy as a checked operation. Document and
builder provide no C copy operation, so their owners disable copying.
Keep fallible completion explicit. A successful builder `finish` publishes
a Document with its own lifetime. The builder owner must still destroy the
builder. The same destructor also cleans up an abandoned build.

### Fallible construction

Use an infallible default constructor and an explicit `noexcept` operation
returning `opentlv::result`. Mark it with `OPENTLV_NODISCARD`. For caller-stored cursors,
use the existing `init` member. Check it before using the cursor. A failed
first call permits a retry, and a failed reinitialization preserves the
active stream. This lets even an immovable tree cursor initialize in place.

For a new owning handle, use a named factory taking an output owner by
reference. Acquire into a local handle and replace the output only on
success. A failed first acquisition leaves an empty owner empty, and a
failed replacement leaves the original resource usable. The factory can
return the exact C failure with exceptions disabled. A throwing constructor
would require another error path, and a nullable handle alone would lose the
reason for failure.

This application-side factory illustrates the contract with the
`OpenTLV::document` target. The owner itself needs no allocation.

```cpp
#include <opentlv/core/attributes.h>
#include <opentlv/core/result.hpp>
#include <opentlv/document/document.h>
#include <memory>

struct document_deleter {
    void operator()(opentlv_document_t *document) const noexcept
    {
        opentlv_document_destroy(document);
    }
};

using document_owner = std::unique_ptr<opentlv_document_t, document_deleter>;

OPENTLV_NODISCARD opentlv::result create_document(const opentlv_document_options_t &options,
                                                  document_owner &out) noexcept
{
    opentlv_document_t *created = nullptr;
    const auto code = opentlv_document_create(&options, &created);
    if (code == OPENTLV_OK) {
        out.reset(created);
    }
    return opentlv::from_c(code);
}
```

## Results and exceptions

Use `OPENTLV_NODISCARD` from `opentlv/core/attributes.h` in both C and C++
declarations whose results should be checked. Checked C++ operations are
`noexcept`. Their `opentlv::result` return value preserves the C result code.
For example, a reader returns `opentlv::result::end` at an element boundary and
`opentlv::result::truncated` when input ends inside an element. No exception
may cross the C ABI. The [error-handling contract](error-handling.md)
defines the policy for throwing overloads and fallible resource acquisition.

Use `opentlv::category(code)` to group results that share recovery logic.
For logging, `opentlv::result_string(code)` returns a read-only C string valid
for the lifetime of the program. Both lookups accept codes representable by
`opentlv_result_t`.

| `opentlv::result_category` | `opentlv::result` | Meaning |
| --- | --- | --- |
| `success` | `ok` | The operation completed. |
| `end` | `end` | The reader exhausted its input at an element boundary. |
| `invalid_argument` | `null_arg`, `invalid_arg`, `callback` | A required pointer is null, a format or cursor is invalid, or a format callback violated its contract. |
| `malformed_data` | `invalid_tag_size`, `invalid_length`, `nesting`, `malformed` | An identifier, length or framing violates the wire profile, or a child extends past its parent. |
| `truncated` | `truncated` | Input ends inside a tag, length or payload. |
| `capacity` | `buffer_too_short`, `depth`, `allocation`, `limit` | The destination is too small, a constructed element needs a frame beyond the workspace or depth limit, an allocator failed, or a document limit would be exceeded. |
| `range` | `native_size`, `overflow` | A logical count exceeds `SIZE_MAX`, or a sum exceeds its result type's maximum. |
| `unsupported` | `unsupported` | The format lacks the requested capability. |
| `unknown` | Any unassigned code | `result_string` returns `"unknown result"`. |

Pass an optional `opentlv::diagnostic` pointer to a one-shot read or write,
`next` on either reader, or `write` on either writer for byte-level details. Its `result`
matches the return value on every call. When the reader measures an incomplete
field, `field` is
`diagnostic_field::tag`, `diagnostic_field::length` or `diagnostic_field::value`
on truncation or when a child exceeds its parent. In the latter case,
availability ends at the parent's boundary. An insufficient output buffer
sets `diagnostic_field::element`. The `std::size_t offset` gives the start of that field
or element relative to the one-shot buffer or the original cursor buffer.
The `std::uintmax_t required` and `available` counts give its full byte
size and the bytes available at that offset. When no field was measured,
the diagnostic reports `diagnostic_field::none` with zero offset and counts.
This includes classifier rejection, even if the classifier returns `truncated`.

For example, if an append starts at offset 4 and needs five bytes but only
two remain, the diagnostic contains `opentlv::result::buffer_too_short`,
`opentlv::diagnostic_field::element`, `offset == 4`, `required == 5` and `available == 2`.

## Checking the contract

The [reader tests](../tests/io/cpp_reader_test.cpp) check independent cursor
copies, views surviving cursor destruction and failed reinitialization.
The [tree writer tests](../tests/io/cpp_tree_writer_test.cpp) check the
disabled copy and move operations at compile time and exercise failed
completion and retry. The [Document lifecycle tests](../tests/document/lifecycle_test.cpp)
check the C factory's failure output and allocator cleanup.

Run `python tests/check_public_api.py` from the repository root to compile
each public header on its own. The check compiles every `.h` header in
C99 and C++17, and every `.hpp` header in C++17. Rejection probes check
the C++ umbrella's diagnostic in C++11 and C++14.
The [package checks](architecture.md#verification) build and run C99 and C++17
consumers against the build tree and a relocated installation for both static
and shared libraries. The same checks build the [documented examples](../README.md#run-the-examples)
against the relocated installation and compare their output with the expected bytes.
They also compile and run the Core sizing and IO reading programs shown above,
each linked to its documented target.

The package checks also build and run the C99 and C++17
[tree examples](../README.md#run-the-examples) with strict warnings, and the
`abi-layout` test checks the [C++17 signatures](../tests/baselines/v0.2.0/cpp_api.cpp)
added for v0.2.0.

When adding a wrapper, exercise it alongside its C operation on the same
input and compare wire bytes, results, diagnostic details and output state
on success, end and failure as applicable.
