# Compiler portability policy

The public headers target C99 and the C++ wrappers require C++17. A newer
language mode may improve diagnostics without raising either minimum. MSVC
builds exercise the C dialect selected by CMake and the installed toolset.
MSVC provides C11 and C17 switches and has no strict C99 mode.
[Microsoft C language modes](https://learn.microsoft.com/en-us/cpp/build/reference/std-specify-language-standard-version#c-standards-support)

## Hosted C library dependencies

The IO writer uses `memcpy` from `<string.h>` to copy tag and payload bytes.
Document uses `memcpy` for node storage and source locations and `memcmp`
for tag lookup. Its default allocator calls `malloc` and `free` from
`<stdlib.h>`. Supplying allocator callbacks changes how Document obtains and
releases blocks. The build still includes the default allocator and requires
the byte-copy and comparison routines. See the [Document allocator contract](document.md#allocation).

## Headers and names

Keep language and capability detection in
[`opentlv/core/compiler.h`](../include/opentlv/core/compiler.h).
Compare `OPENTLV_C_VERSION` with `OPENTLV_C99`, `OPENTLV_C11`, `OPENTLV_C17`
or `OPENTLV_C23`, or use `OPENTLV_HAS_C11`, `OPENTLV_HAS_C17` and
`OPENTLV_HAS_C23` in preprocessor conditions. The version defaults to the
C99 value in C++ and when C supplies no version macro. Use `__cplusplus` or
`_MSVC_LANG` to select C++ features. Prefer a standard spelling in a language
mode that supports it. For extensions, query `OPENTLV_HAS_ATTRIBUTE(name)`,
`OPENTLV_HAS_BUILTIN(name)` or `OPENTLV_HAS_DECLSPEC_ATTRIBUTE(name)`.
Each yields zero when its compiler probe is unavailable.

Public macros use `OPENTLV_`. Private portability helpers use
`OPENTLV_DETAIL_`. Undefine a header-local helper after its last expansion
when possible. Put shared implementation-only helpers under
`src/<module>/internal/`, outside the installation. Use a unique path-derived
include guard and reject user predefinitions of public attributes and the
assertion before defining them. Keep native `static inline` for
header-defined functions. Keep language detection in `compiler.h` to avoid
duplicating it in a separate `language.h`.
The [naming conventions](../NAMING.md#macros) cover export annotations,
reserved identifiers and header guards.

## Public inventory

The four approved macros are available from
[`opentlv/core/attributes.h`](../include/opentlv/core/attributes.h).
A diagnostic macro may expand to nothing because a caller can still perform
the operation correctly. A semantic macro must enforce its documented
guarantee in every supported mode or reject the unsupported use at compile time.

| Candidate | Decision | Syntax, purpose and fallback |
| --- | --- | --- |
| `OPENTLV_NODISCARD` | Retain | Prefix a function declaration, e.g. `OPENTLV_NODISCARD int read_value(void);`, when callers must inspect its result. Use `[[nodiscard]]` in C++17 or C23, then detected `warn_unused_result`, then an empty expansion. |
| `OPENTLV_MAYBE_UNUSED` | Retain | Prefix an intentionally unused declaration, e.g. `OPENTLV_MAYBE_UNUSED int value;`. Use `[[maybe_unused]]` in C++17 or C23, then detected `unused`, then an empty expansion. |
| `OPENTLV_FALLTHROUGH` | Retain | Write `OPENTLV_FALLTHROUGH;` immediately before the next case label after intentional fallthrough. Use `[[fallthrough]]` in C++17 or C23, then detected `fallthrough`. With an empty expansion the caller's semicolon forms a null statement. |
| `OPENTLV_STATIC_ASSERT(expr, msg)` | Approve | Check a compile-time invariant in a header shared by C and C++. See the workspace layout example below. |
| `OPENTLV_DEPRECATED` | Defer | Introduce a diagnostic and its message syntax when a supported public declaration has a replacement and a deprecation period. |
| `OPENTLV_NORETURN` | Defer | The public error paths return result codes. A future declaration needs a proven non-returning contract before callers or compilers may rely on it. |
| `OPENTLV_ALIGNAS` | Defer | Current caller-owned records use their native alignment. An explicit requirement would affect allocation and ABI and needs a concrete record and matching allocator contract. |
| `OPENTLV_ALIGNOF` | Defer | Consumers supply typed workspace arrays and the Document allocator promises malloc-compatible storage. The existing C++ ABI probe can query alignment directly. Revisit for a C API that needs a type alignment value. |

### Workspace layout assertion

The assertion takes an integer constant expression and a string
literal, with a caller-supplied semicolon at file or block scope. It uses
`static_assert` in C++17 and C23 and `_Static_assert` in C11/C17.
In C99 each successful assertion declares the same function returning a
pointer to a one-element array. A false expression gives a negative bound.
A runtime bound would make the function type variably modified, which C99
forbids for a declaration with linkage. The declaration requires no storage.
The C99 diagnostic may omit the message text. Native C++ template checks can
continue to use `static_assert`.

A consumer targeting the x86/x64 ABI profiles can check its traversal frame
storage at compile time. Placing a frame after one byte also checks the padding
that these profiles require for its alignment.

```c
#include <opentlv/core/attributes.h>
#include <opentlv/core/structure.h>
#include <stddef.h>

#if defined(_M_X64) || (defined(__x86_64__) && !defined(__ILP32__)) || defined(_M_IX86)
struct frame_slot {
    char prefix;
    opentlv_frame_t frame;
};
OPENTLV_STATIC_ASSERT(sizeof(opentlv_frame_t) == 2 * sizeof(size_t), "frame size");
OPENTLV_STATIC_ASSERT(offsetof(struct frame_slot, frame) == sizeof(size_t), "frame alignment");
OPENTLV_STATIC_ASSERT(offsetof(opentlv_frame_t, start) == 0, "frame start");
OPENTLV_STATIC_ASSERT(offsetof(opentlv_frame_t, end) == sizeof(size_t), "frame end");
#endif
```

## Private inventory

A shared private macro needs a reusable purpose in the implementation.
For semantic annotations, prove the contract at every caller. For production
optimization, record a representative workload and a measured benefit before
applying the hint.

| Candidate | Decision | Rationale |
| --- | --- | --- |
| `OPENTLV_DETAIL_NONNULL` | Defer | Optional diagnostics and empty views permit null pointers. A candidate helper needs a per-parameter proof that also preserves any required null-input checks. |
| `OPENTLV_DETAIL_RESTRICT` | Defer | Some public operations require separate output storage. Extending an aliasing promise to private accesses requires a caller and lifetime audit plus a measured benefit. |
| `OPENTLV_DETAIL_FORCE_INLINE` | Defer | Fixed-field helpers already use native `static inline`. A forced form needs evidence that call overhead warrants its code-size cost and must preserve linkage. |
| `OPENTLV_DETAIL_LIKELY` | Defer | A success path alone does not establish branch frequency. Revisit with a representative branch profile and a measured improvement. |
| `OPENTLV_DETAIL_UNLIKELY` | Defer | Malformed input and short buffers are ordinary parser outcomes. A cold-path hint needs measurements for the relevant input distribution. |

## Hosted compiler evidence

The following results come from [Fixed TLV run 48799915598](https://github.com/OpenTLV/opentlv/actions/runs/48799915598).
The [workflow](../.github/workflows/fixed-tlv.yml) runs additional steps on
scheduled and manually dispatched builds.

| Compiler | Executed checks | Coverage limits in this run |
| --- | --- | --- |
| GCC 13.3, Linux x64 | Debug and Release contracts. The standalone header and attribute probes passed in C99, C11, C17 and C++17, including rejection of the C++ umbrella in C++11/14. | The probe skipped final C23 because the compiler reported a draft mode. [Linux job log](https://github.com/OpenTLV/opentlv/actions/runs/48799915598/job/150035149252) |
| Clang 18.1.3, Linux x64 | Release contracts and Debug contracts with AddressSanitizer and UndefinedBehaviorSanitizer passed. | The separate Clang public-header and attribute probe step was skipped. |
| clang-cl, Windows | None in this run. | The header script accepts `--clang-cl clang-cl` and checks the Windows MSVC target. Hosted execution of that command is unverified. |
| MSVC v143, Windows | Contracts, ABI layout and native-size cases passed on [x86 Release](https://github.com/OpenTLV/opentlv/actions/runs/48799915598/job/150035149491) and [x64 Debug](https://github.com/OpenTLV/opentlv/actions/runs/48799915598/job/150035149273). | Windows package checks and repeated contracts were skipped. These builds did not exercise the standalone attribute diagnostic probes. |

MSVC C can compile the three diagnostic annotations with empty expansions.
A separate local x64 probe discarded the result of an `OPENTLV_NODISCARD`
function. With `/W4 /WX`, MSVC accepted the call in both `/std:c11` and
`/std:c17` and diagnosed it with C4834 in `/std:c++17`. MSVC C callers
must check required results even when the compiler emits no warning.
With GCC's `warn_unused_result`, even a cast to `void` can still warn.

## Implementation and coverage

The production usage counts below use revision `bb5ab93` as their audit baseline.
Track definitions, documentation and verification probes against the approved
macro inventory. Count usage against applicable production sites for each
macro. Record compiler/mode skips alongside probe results.
Use N/A for usage only after identifying why there is no relevant site.

- **Public definitions and documentation.** Of four approved macros, four
  are defined in `attributes.h` and four are documented in the public inventory.
- **Verification ([#167](https://github.com/OpenTLV/opentlv/issues/167)).**
  All four have [compiler probes](../tests/check_public_api.py). Assertion
  probes cover true, false and nonconstant expressions, reserved predefinition,
  declarations on matching lines in separate headers and repeated block use.
- **Assertion usage.** The probes compile the [workspace example](#workspace-layout-assertion)
  against the frame size, alignment and offsets from the
  [layout baseline](../tests/baselines/v0.2.0/abi_layout.cpp). Production usage
  is N/A. C code uses typed frame members directly, and the two C++ classifier
  template checks use native `static_assert`.
- **Applicable result checks ([#166](https://github.com/OpenTLV/opentlv/issues/166)).**
  The public headers have 52 annotated C exports and 74 annotated C++
  declarations or definitions including helpers. The [internal C audit](#internal-c-results)
  accounts for all 47 private value-returning functions.
- **Other production uses.** At the audit baseline, the two production
  switches return from every case, so fallthrough usage is N/A.
  `OPENTLV_MAYBE_UNUSED` has zero production uses. The Document callbacks
  explicitly discard unused parameters, which also handles compilers with
  empty attribute expansions.
- **Private definitions ([#168](https://github.com/OpenTLV/opentlv/issues/168)).**
  All five candidates are deferred. The approved private inventory is empty,
  so this decision requires zero definitions, probes or production uses.
  Reopen a candidate when its evidence meets the criteria above.

### Local assertion checks

GCC and Clang passed the public header probes in C99, C11, C17, C23 and
C++17 on Linux x64. Separate MSVC x86 and x64 probes passed under `/W4 /WX`
in default C, C11, C17 and C++17. They compiled the frame example and repeated
assertions and rejected a false condition, a runtime parameter and a reserved
predefinition. The C++17 ABI layout executable passed on all four targets.
The local run did not exercise clang-cl.

## Internal C results

The full inventory for #166 contains 47 definitions under `src/`, including
callbacks and private header functions. To reconcile the estimate of 43
candidates, the table below accounts for 43 non-pointer results and four pointer
results (`default_allocate`, `opentlv_document_allocate`,
`opentlv_document_node_bytes` and `first_of`). All 47 definitions in the
`bb5ab93` baseline are present. Of the 27 status results, 25 require an
annotation. Of the 20 other results, 19 require one.

The table lists the annotated definitions and how their callers consume the
results. Coverage is 7/7 applicable functions in Core, 9/9 in IO and 28/28
in Document.

| Source under `src/` | Annotated functions | Use at the calls |
| --- | --- | --- |
| `core/fixed.c` | `valid_length_field`, `length_fits`, `valid_format`, `add_native_sizes` | Predicates gate field operations. Size calculations check or return the addition status. |
| `core/internal/{fixed,validation}.h`, `core/result.c` | `opentlv_fixed_length_decode`, `opentlv_value_check`, `describe` | Callers use the decoded length, check or return the view validation status, or select the result category or message. |
| `io/reader/reader.c`, `io/writer/writer.c` | `read_element`, `write_element` | Flat operations return the framing status. Cursor operations check it before advancing. |
| `io/reader/tree_reader.c` | `missing_storage`, `current_limit`, `tree_reader_close_element` | The reader checks storage and bounds and returns the status of the closing event. |
| `io/writer/tree_writer.c` | `check_cursor`, `open_value_size`, `tree_writer_close_element`, `check_growth` | The writer checks cursor, length and capacity results and passes the close status to its diagnostic reporter. |
| `document/document.c`, `document/internal/storage.h` | `default_allocate`, `opentlv_document_allocate` | Document, builder and node creation retain the allocated pointer and check for allocation failure. The default allocator is called through the allocator callback. |
| `document/internal/storage.h` | `opentlv_document_node_foreign`, `opentlv_document_invalid_position`, `opentlv_document_check_limits`, `opentlv_document_node_create` | Ownership and position checks gate access and edits. Edit, import and fixture code check or propagate applicable limit and allocation results before linking nodes. |
| `document/internal/storage.h` | `opentlv_document_node_encoded_size`, `opentlv_document_subtree_nodes`, `opentlv_document_node_bytes`, `opentlv_document_node_bytes_size`, `opentlv_document_node_block_size`, `opentlv_document_node_location` | Callers use the sizes and counts for accounting, measurement and release. They use the byte views for lookup and encoding and copy the recorded location to the caller. |
| `document/editing.c`, `document/navigation.c` | `create_checked`, `check_node`, `check_parent`, `first_of` | Edits check creation before committing. Navigation checks handles and uses the first node for traversal or lookup. |
| `document/encode.c` | `opening`, `visit`, `walk_subtree`, `walk_roots`, `measure` | The opening event selects the next traversal step. Visit and walk failures stop traversal. Measurement gates publication of the size and writing. |
| `document/import.c` | `event_element`, `close_node`, `append`, `read_events`, `import_subtree`, `import_constructed`, `event_location` | Import and builder callers consume the event kind and check or propagate each status before committing an edit or publishing a document. |

Three definitions have an optional or non-actionable result.

- **IO — `opentlv_diagnostic_report`.** All current callers return the result.
  The helper writes an optional diagnostic and echoes the supplied status.
  A caller that already holds the status can use it solely to populate the diagnostic.
- **Document — `stored_kind`.** The writer invokes this classifier through a
  callback. The generic dispatcher checks callback status. This implementation
  copies the stored kind to its output and always returns `OPENTLV_OK`.
- **Document — `opentlv_document_release_subtree`.** Erase and replacement
  subtract the returned count from the live document. Destruction, failed
  staged import and fixture cleanup only need to release the blocks.

The annotations apply to the private definitions. Calls through the public
allocator and classifier callback types still rely on the caller checking the
result.

A probe called `opentlv_value_check` and discarded its result. GCC 15.2 and
Clang 21.1.8 each diagnosed the call under strict warnings in C99 and C23.
Casting the call to `void` still triggered the GCC C99 diagnostic. MSVC
19.52 accepted the discarded result under `/W4 /WX` in C11 and C17 and
issued C4834 in C++17. The MSVC C builds use the empty fallback. A SAL
annotation would require a separate static-analysis check.
