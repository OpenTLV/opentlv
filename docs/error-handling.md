# Error handling and diagnostics

Core, IO and Document share one checked outcome, `opentlv_result_t` in C99
and `opentlv::result` in C++17. Use the result to decide whether an operation
completed. A diagnostic adds byte counts when the operation can identify a
field. Neither reporting a result nor requesting those counts allocates memory.

## Handling a result

- On `OPENTLV_OK`, consume the operation's outputs. Document navigation and
  lookup can succeed with a null node, for example when a child is absent.
- On `OPENTLV_END`, a reader reached an element boundary and has no more
  input. Finish a read loop here. A structural end *event* is a successful
  read that closes one container, so keep reading after that event.
- On an error, propagate the exact code unless the enclosing operation
  defines a translation. For example, a whole-document parse consumes normal
  reader exhaustion and returns `OPENTLV_OK` with the completed Document.
  When more than one check fails, the operation's documented order determines
  the result.

`opentlv_result_category` groups codes for common handling. Within the
capacity category, short output calls for more destination bytes, depth may
require more frames, and allocation signals a refused storage request.
Use the exact code when these remedies differ. For logs,
`opentlv_result_string` supplies read-only static text. A representable
unassigned code maps to the unknown category and the text `"unknown result"`.
Callers own logging, formatting and recovery. The [C++ result table](cpp-api.md#results-and-exceptions)
lists every named code and category.

A classifier returns an error to reject a tag. Classification forwards that
code, including a representable unassigned value. Returning `OPENTLV_END`, or
returning `OPENTLV_OK` without a valid kind, produces `OPENTLV_ERR_INVALID_ARG`.
The kind output is published only on success. A Document allocator signals a
refused request with a null pointer, which becomes `OPENTLV_ERR_ALLOCATION`.
Rollback covers library state. Calls already made to a classifier or
allocator can be visible in the caller's context.

## Optional byte diagnostics

For a flat or tree read or write, C callers can use a `_with_diagnostic`
entry point with a caller-owned `opentlv_diagnostic_t`. C++ callers can pass
an `opentlv::diagnostic` pointer. Each call overwrites the entire supplied
record, including on success, exhaustion and invalid arguments. Its
`result` equals the return value. Omitting the record skips field reporting
and C++ record conversion and gives the same result and output state.

| What the IO operation detected | Field | Offset and counts |
| --- | --- | --- |
| Incomplete root or flat input | Tag, length or value | Start of the incomplete field, its full required byte count and the bytes available there. |
| Child extends beyond its parent | Tag, length or value | Start of the incomplete field. Available bytes stop at the parent's boundary. |
| Insufficient output capacity | Element | Start of the proposed write, bytes needed for this step and remaining capacity. For a tree begin event the step writes the header. |
| No measured field, including classifier rejection | None | Offset, required and available are all zero. |

Offsets are relative to the supplied one-shot buffer or the start of the
cursor's buffer. Counts use `uintmax_t` so they can hold a wire length even
when it exceeds `SIZE_MAX`. Inspect the field before using the counts. For
example, a classifier can return `OPENTLV_ERR_TRUNCATED` for a completely
framed tag. That diagnostic has no measured field.

## Failure state and retry

| Operation | What the caller can rely on after end or failure |
| --- | --- |
| Cursor initialization and stepping | Failed initialization preserves the previous cursor. A failed step or exhaustion preserves the position, frames, element or event output, and destination bytes. A truncated root requires restarting the reader with more input. A malformed child requires correcting the input within its parent. |
| Fixed length field | A truncated read sets `consumed` to the available prefix and preserves the decoded length. A short field write preserves both `written` and the destination. |
| One-shot element IO | A failed read or exhaustion preserves both the element and `consumed`. A short write sets `written` to the required size and writes no bytes. Other write errors preserve `written`. |
| Document or builder creation, whole-document parse | The output pointer keeps its previous value. The call releases its temporary allocations. Only success transfers an object to the caller for destruction. |
| Document edit or builder add | A rejected edit preserves the tree, revision, handles and views. A rejected event preserves earlier accepted events. The caller can correct and retry the event or destroy the unfinished builder. |
| Builder finish | An open container gives `OPENTLV_ERR_INVALID_ARG` and preserves the builder and output. Close the container and retry. A successful finish transfers one Document and leaves the builder to be destroyed separately. |
| Document measurement and encoding | Failed measurement preserves the size output. Encoding writes no destination bytes on failure. Short output reports the required size in `written`. Other failures preserve it. Document parse and encode workspaces are scratch storage with unspecified contents after the call. |

Destruction is infallible and accepts a null Document or builder pointer.
The [ownership and lifecycle contract](c-ownership-lifecycle.md) defines
cleanup and view lifetimes. The [structural IO contract](structural-io.md#failure-behavior)
and [Document import contract](document-import.md#failure) specify check order
where several failures are possible.

## C++ policy and compatibility

Checked C++ operations are marked `OPENTLV_NODISCARD`, return `opentlv::result`
and are `noexcept`. Callers can use them with exceptions disabled. Use `from_c` and
`to_c` to preserve the code across wrappers. Keep fallible acquisition
explicit and publish ownership only on success. A destructor releases an
acquired resource. Any finalization whose outcome matters to the caller
belongs in a checked operation such as `finish`. C callbacks must return
normally. An adapter for a throwing callback must translate its failure
inside the adapter.

The public API uses only the result-returning form for fallible operations.
An application that wants exceptions can translate a result after the call,
once it has handled normal exhaustion and captured any diagnostic it needs.
A second, throwing overload for each operation would duplicate the interface
and require an exception type and a mapping for exhaustion, callback errors
and optional details. The existing result covers all three libraries, so
this contract requires no additional error type or naming exception.
The reserved C result spellings are documented in the [naming conventions](../NAMING.md#enumerators).

Two differences matter when adopting this contract. Document parsing returns
the result alone. For field-level framing diagnostics during import, feed
Tree Reader events to a builder. Document also exposes a C interface to
C++17 callers. A [C++ owning factory](cpp-api.md#fallible-construction)
preserves the Document creation result and replaces the output owner only on success.

This policy requires no caller migration or change to exported signatures,
enum values, diagnostic layouts or C++ overload resolution. Future proposals
that extend the result enum or caller-allocated records need a review against
the [API and ABI baseline](api-abi.md), including C/C++ conversions, category
and message mappings, and behavior for unknown values.

## Validation

The [result mapping tests](../tests/core/result_test.cpp) exercise every named
code and representable unassigned codes in both languages. The
[IO diagnostics tests](../tests/io/diagnostic_test.cpp) check stale records,
short buffers and offsets. The [C++ tree reader tests](../tests/io/cpp_tree_reader_test.cpp)
compare reads with and without diagnostics against C. The [Document import tests](../tests/document/import_test.cpp)
exercise allocation failure, event retry and ownership transfer, and the
[encoding tests](../tests/document/encode_test.cpp) check required sizes and
preservation of destination bytes.
