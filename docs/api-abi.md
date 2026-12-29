# Core and IO API and ABI baseline for v0.1.0

`OpenTLV::core` contains the fixed-format primitives. Its sources and public
headers require only Core and the standard library. `OpenTLV::io` links Core
publicly and adds the reader and writer. A Core-only consumer can include
`<opentlv/core/formats/fixed.h>` or its `.hpp` counterpart and link Core alone.
The umbrella headers `<opentlv/tlv.h>` and `<opentlv/tlv.hpp>` expose both modules.

v0.2.0 renames every public identifier to follow the [naming conventions](../NAMING.md).
This page lists the v0.1.0 interface under its current names. The released
inventories keep the v0.1.0 names. See [migrating from v0.1.0](#migrating-from-v010).

Generic Core adds six [C signatures](../tests/abi/format-functions.inc) and two [Core headers](format-core.md). The package audit checks the union of these additions and the released v0.2.0 inventory for both linkages.

The optional `OpenTLV::ber` library links Core and exports
`opentlv_format_init_ber` and the [standalone field operations](ber-v0.4.md#fields).
The [BER signature inventory](../tests/abi/ber-functions.inc) covers the initializer,
default limits and seven field operations. Its descriptor uses the existing Format record.
The installed C99 and C++17 examples exercise the static and shared targets.
[BER framing](ber-v0.4.md)

Generic Document adds eleven exported C functions in the existing Document
headers. Its new options, source observation and scratch records have their
own types. The package checks exercise C99 and C++17 consumers and audit
the exported names against the [Document additions](../tests/abi/document-format-functions.inc).

## C99 binary interface

The [Core](../tests/baselines/v0.1.0/core.h) and [IO](../tests/baselines/v0.1.0/io.h) inventories
record the names, parameter types and return types of all 20 external
functions. Consumers include the [public headers](../include/opentlv).

| Library | Functions |
| --- | --- |
| Core (10) | Two result lookups, two checked size operations, value initialization and validation, fixed-length read and write, header and element measurement |
| IO (10) | One-shot read and write, reader and writer initialization, cursor read and write, and diagnostic variants of all four read and write operations |

The C records below are caller-allocated. Member order matters even when a
function takes its record by pointer. For example, an application allocates an
`opentlv_reader_t` and the library writes its cursor state into that storage.

| C record | Members in declaration order |
| --- | --- |
| `opentlv_tag_t`, `opentlv_length_t` | `const uint8_t *data`, `size_t size` |
| `opentlv_value_t` | `const uint8_t *data`, `opentlv_size_t size` |
| `opentlv_element_t` | `opentlv_tag_t tag`, `opentlv_value_t value` |
| `opentlv_fixed_identifier_t` | `size_t size` |
| `opentlv_fixed_length_t` | `size_t size`, `opentlv_byte_order_t byte_order` |
| `opentlv_fixed_format_t` | `opentlv_fixed_identifier_t identifier`, `opentlv_fixed_length_t length` |
| `opentlv_diagnostic_t` | `opentlv_result_t result`, `opentlv_diagnostic_field_t field`, `size_t offset`, `uintmax_t required`, `uintmax_t available` |
| `opentlv_reader_t` | `const uint8_t *data`, `size_t size`, `size_t pos`, `opentlv_fixed_format_t format` |
| `opentlv_writer_t` | `uint8_t *data`, `size_t capacity`, `size_t pos`, `opentlv_fixed_format_t format` |

The four C enums also participate in the ABI. The values below include the
gaps in the result codes.

| C enum | Enumerators and values |
| --- | --- |
| `opentlv_result_t` | `OPENTLV_OK` = 0, `OPENTLV_END` = 1. With prefix `OPENTLV_ERR_`, `TRUNCATED` = 3, `INVALID_TAG_SIZE` = 5, `INVALID_LENGTH` = 6, `NULL_ARG` = 10, `INVALID_ARG` = 11, `BUFFER_TOO_SHORT` = 14, `OVERFLOW` = 16, `NATIVE_SIZE` = 17. |
| `opentlv_result_category_t` | With prefix `OPENTLV_RESULT_CATEGORY_`, `SUCCESS`, `END`, `INVALID_ARGUMENT`, `MALFORMED_DATA`, `TRUNCATED`, `CAPACITY`, `RANGE`, `UNKNOWN` have values 0 through 7 in order. |
| `opentlv_byte_order_t` | With prefix `OPENTLV_BYTE_ORDER_`, `UNKNOWN`, `BIG_ENDIAN`, `LITTLE_ENDIAN` have values 0 through 2 in order. |
| `opentlv_diagnostic_field_t` | With prefix `OPENTLV_DIAGNOSTIC_FIELD_`, `NONE`, `TAG`, `LENGTH`, `VALUE`, `ELEMENT` have values 0 through 4 in order. |

The library and caller must agree on the target C ABI, including the calling
convention, pointer and `size_t` widths, enum representation, alignment and
structure packing. `opentlv_size_t` is `uint64_t`, with maximum `OPENTLV_SIZE_MAX`.
Diagnostic counts use `uintmax_t`. The [layout baseline](../tests/baselines/v0.1.0/abi_layout.cpp)
records native sizes, alignments and member offsets for x86-64 with eight-byte
pointers and for Win32 with MSVC packing. On the wire, the chosen tag width,
length width and byte order determine the encoding independently of native
struct layout. See the [fixed format](fixed-tlv.md).

The C source interface also includes the language and feature macros
`OPENTLV_C_VERSION`, `OPENTLV_C99`, `OPENTLV_C11`, `OPENTLV_C17`, `OPENTLV_C23`,
`OPENTLV_HAS_C11`, `OPENTLV_HAS_C17`, `OPENTLV_HAS_C23`, `OPENTLV_HAS_ATTRIBUTE`,
`OPENTLV_HAS_BUILTIN` and `OPENTLV_HAS_DECLSPEC_ATTRIBUTE`. The declaration and
statement attributes are `OPENTLV_NODISCARD`, `OPENTLV_MAYBE_UNUSED` and `OPENTLV_FALLTHROUGH`.
Use `OPENTLV_STATIC_ASSERT(expr, msg)` from `opentlv/core/attributes.h` for compile-time
checks in shared C and C++ headers. See the [workspace layout example](compiler-portability.md#workspace-layout-assertion).

## C++17 source interface

Consumers compile the inline C++ operations from the installed headers.
The wrappers access the compiled library through functions with C linkage
and pass native C types across that boundary.

Every type and operation below is in the `opentlv` namespace.

| Area | Public types | Public operations |
| --- | --- | --- |
| Views | `byte_view`, `mutable_byte_view`, `tag_view`, `length_view`, `value_view`, `element_view` | `make_value_view`, `validate` |
| Sizes | `logical_size` | `size_to_native`, `size_add` |
| Fixed format | `byte_order`, `fixed_identifier`, `fixed_length`, `fixed_format` | `read_length`, `write_length`, `header_size`, `element_size` |
| Results | `result`, `result_category`, `diagnostic_field`, `diagnostic` | `category`, `result_string` |
| Reader | `reader` | Free `read`. Members `init`, `next`, `position`, `format`. |
| Writer | `writer` | Free `write`. Members `init`, `write`, `position`, `format`. |

`opentlv::to_c` and `from_c` provide field-by-field or enum conversions
for the 12 C/C++ type pairs in the [interoperability table](cpp-api.md#types-and-c-interoperability).
Both cursors are default-constructible. Copies of a reader have independent
positions. A writer disables copy and move operations.

## Visibility and verification

Public C declarations use `OPENTLV_CORE_API` or `OPENTLV_IO_API`. For a
static build these expand to empty and archive members supply the external
definitions. Shared builds with GCC or Clang on Unix use hidden visibility
by default and mark public functions with default visibility. On Windows,
each DLL uses `dllexport` when defining its functions and its consumers use
`dllimport` through the CMake target. The libraries expose functions only.
Core implementation helpers have internal linkage. The IO reader and writer
share two `static inline` helpers in the private header
`src/io/internal/diagnostic.h`, outside the installed include tree.

The following Release builds each supplied the ten listed Core functions and
the ten listed IO functions in both static and shared libraries.

| Local target and toolchain | Additional observations |
| --- | --- |
| Windows x64, MinGW-w64 GCC 16.2 and MSVC 19.52 | C99 and C++17 consumers compiled and ran against the build tree and the relocated installation. |
| Windows x86, MSVC 19.52 | Archive symbols carry a leading underscore. The IO DLL imported Core. The Core DLL imported only Windows and C runtime libraries. |
| Linux x86-64, cross-compiled with Clang 18.1.6 for glibc and musl | The IO shared object listed Core in `DT_NEEDED`. Core had no IO dependency. The musl shared objects also exported `_init` and `_fini`, whose addresses matched the ELF loader's `DT_INIT` and `DT_FINI` entries. |

Run the header and package checks from the repository root. The symbol audit
supports Linux ELF and Windows PE/COFF. The [header check](architecture.md#verification)
uses GCC or Clang and also accepts `--clang-cl clang-cl` on Windows.

```sh
python tests/check_public_api.py
python -m unittest discover -s tests -p test_check_symbols.py
python tests/check_cmake_package.py --check-symbols
python tests/check_cmake_package.py --check-symbols --shared
```

The source and install checks require exactly the paths in the current
[public header inventory](../tests/baselines/v0.2.0/headers.txt) and the
[internal wrapper header list](../tests/release_baseline.py). The public
inventory covers the 17 C headers and 14 C++ headers released in
[v0.1.0](../tests/baselines/v0.1.0/headers.txt) and the
[v0.2.0 additions](#additions-for-v020). Each header compiles in its own
translation unit. Core headers and C sources also compile with only Core
available. IO and umbrella headers compile with only Core and IO, and
Document headers with only Core and Document. The package checks
compile the installed headers through their imported targets and check the
public links from IO and Document to Core in the build tree and both install
locations. The static Document target also supplies IO as a link-only dependency.

The symbol check compares each library's static definitions or shared exports
with its [current inventory](../tests/baselines/v0.2.0/). The header, symbol
and package checks first confirm that the current inventories keep every
released v0.1.0 header, and every released function under its name in the
[rename map](../tests/baselines/v0.2.0/renames.h). For static archives, GNU `nm` reports
externally defined symbols. The MSVC check reads the archive's public symbol index and skips
compiler-generated entries for pooled string literals (`??_C@` COMDATs). For
`__xmm@` vector literals it also verifies the 16-byte read-only COMDAT in
the COFF symbol table. For
shared ELF libraries, the check uses `objdump -p` to identify loader entries
by address and reports them separately. An extra symbol, a missing name, or
a function in the wrong library fails the comparison. Fixture tests exercise
the symbol parsers with saved ELF and PE/COFF tool output.

The header check compiles each released C function pointer signature in
C99 through the rename map. Both the library test build and the C++ package checks compile
`abi-layout`. Every target checks C signatures, enum values, declared C
record member types and the [C++17 function and member signatures](../tests/baselines/v0.1.0/cpp_api.cpp).
The released probes stay unchanged: `tests/abi/` includes the rename map
before each of them, so they check every v0.1.0 name under its current name.
On x86-64 with eight-byte pointers and Win32 with MSVC-compatible packing,
the build also checks record sizes, alignments and member offsets. For other
targets CTest reports `abi-layout` as skipped. Run CTest in the build directory
with `-V -R "^abi-layout$"` to see the reason.

## Compare a release candidate

Use the [v0.1.0 inventories](../tests/baselines/v0.1.0/) to check a candidate
for Fixed TLV Core and IO. The [behavior baseline](../tests/baselines/v0.1.0/behavior.md)
records expected bytes, return values, diagnostic offsets, and caller-visible
state after a failed operation. The [CTest inventory](../tests/baselines/v0.1.0/ctest-cases.json)
requires 63 common cases and ten parameterized cases across all 16 wire
layouts. Each supported profile adds `abi-layout` and its native-size cases.

1. Build and run the [compiler and architecture matrix](testing.md#compiler-and-architecture-matrix).
   Select `--require-x64` for Linux and Windows x64 and `--require-x86` for
   MSVC Win32. A skipped layout or missing required case fails that profile.
2. Run the header and both package commands above. Each linkage must expose
   the ten expected functions in each library and run its C99 and C++17
   consumers. In Full CI, the package jobs cover Linux x64, Win32 and Windows x64.
3. Repeat the contract run for the same revision, target, compiler and build
   configuration in a second report directory. For example, after building
   Linux x64 Release, run the commands below. `passed-cases.txt` contains
   sorted case names with LF line endings, so the comparison excludes paths,
   timings and execution order.

```sh
python3 -B tests/run_ctest.py build-tests Release reports/first --require-x64
python3 -B tests/run_ctest.py build-tests Release reports/repeat --require-x64
cmp reports/first/passed-cases.txt reports/repeat/passed-cases.txt
```

Two local executions on each target produced the following inventories.
Static and shared Release packages on all three targets passed the C99 and
C++17 consumer checks and exposed exactly ten symbols per module. Adding a
passing test changes the digest. The runner accepts additional cases and
still requires each case in the versioned inventory to pass.

| Local configurations | Passing cases per run | SHA-256 of `passed-cases.txt` |
| --- | ---: | --- |
| Linux x64 GCC 15.2 Release and Windows x64 MSVC 19.52 Debug | 225 | `136a6186bcbe06caf3abeb5e093dc43ed99b686fe330ccd4eef94ab34e87d5ee` |
| Win32 MSVC 19.52 Release | 228 | `b6895dc02392d4ab7b95e1fa945592471999d6eb3a53dc9998e562f89d39d098` |

Full CI makes this repeat comparison for GCC x64 Release and both MSVC
contract configurations. Record the candidate SHA, compiler, target ABI,
build configuration, both linkages and the comparison results.
Retain the logs and JUnit reports with
the [Full CI release evidence](quality.md#full-ci-and-release-evidence).
Native layout comparisons apply only to the two documented ABI profiles under
their normal packing and calling conventions. C++17 checks cover source
compatibility when consumers recompile the inline wrappers. Review additions
inside existing headers separately, since the listed signatures can still
compile alongside a new declaration. The package consumers request version
`0.4.0 EXACT`. Testing a later package version
requires selecting that version in the consumer harness. The symbol audit
covers ELF and PE/COFF. The wire vectors cover both byte orders on the
tested hosts.

For a later release, compare against the reviewed v0.1.0 files first. A new
header or export changes an exact inventory and requires review even when
it is an additive API change. For a removed signature, changed layout or
changed behavior, identify the affected callers or wire data and follow the
[compatibility policy](architecture.md#compatibility). Record any intentional
break and migration steps in the PR and changelog. Add accepted expectations
under the new release version and retain the v0.1.0 reference for comparison.

## Migrating from v0.1.0

v0.2.0 applies the [naming conventions](../NAMING.md) to every C and C++
name and provides no compatibility aliases. Signatures, record layouts,
enumerator values and behavior are unchanged, but the exported symbol names
differ. Rebuild C and C++17 callers with the new names. Existing binaries
cannot link against v0.2.0.

The [rename map](../tests/baselines/v0.2.0/renames.h) lists the current name
of every released C function, type, tag, enumerator and macro. Most names
replace the `tlv_` or `TLV_` root with `opentlv_` or `OPENTLV_`, for example
`tlv_reader_next` becomes `opentlv_reader_next`. The names below also change
their object or enum stem.

| v0.1.0 | v0.2.0 |
| --- | --- |
| `tlv_read`, `tlv_read_with_diagnostic` | `opentlv_element_read`, `opentlv_element_read_with_diagnostic` |
| `tlv_write`, `tlv_write_with_diagnostic` | `opentlv_element_write`, `opentlv_element_write_with_diagnostic` |
| `tlv_fixed_header_size`, `tlv_fixed_element_size` | `opentlv_fixed_format_header_size`, `opentlv_fixed_format_element_size` |
| `tlv_field_t`, `TLV_FIELD_<NAME>` | `opentlv_diagnostic_field_t`, `OPENTLV_DIAGNOSTIC_FIELD_<NAME>` |
| `TLV_CATEGORY_<NAME>` | `OPENTLV_RESULT_CATEGORY_<NAME>` |
| `opentlv::core::<name>`, `opentlv::io::<name>` | `opentlv::<name>` |
| `opentlv::core::category`, `opentlv::core::field` | `opentlv::result_category`, `opentlv::diagnostic_field` |
| `opentlv::core::result_category(code)` | `opentlv::category(code)` |

The enum tag of `opentlv_result_category_t` was removed because it would
equal the function `opentlv_result_category`. Include guards follow the
header path, so `OPENTLV_RESULT_H` became `OPENTLV_CORE_RESULT_H`. The
interfaces added after v0.1.0 use the conventions from the start.

## Additions for v0.2.0

The [v0.2.0 inventories](../tests/baselines/v0.2.0/) record the accepted
additions for v0.2.0. They contain the [headers](../tests/baselines/v0.2.0/headers.txt),
the [Core](../tests/baselines/v0.2.0/core.h) and [IO](../tests/baselines/v0.2.0/io.h)
functions, and the [layouts](../tests/baselines/v0.2.0/abi_layout.cpp) of the
new records. The v0.1.0 files above stay unchanged. The `abi-layout` test
compiles both layout probes. The CTest runner still requires every v0.1.0 case.

| Addition | Interface |
| --- | --- |
| Headers | `<opentlv/tlv.h>` includes `opentlv/core/structure.h`, `opentlv/io/reader/tree_reader.h` and `opentlv/io/writer/tree_writer.h`. |
| Core function | `opentlv_classifier_classify(const opentlv_classifier_t *, const opentlv_tag_t *, opentlv_kind_t *)`. Core now exports 11 functions. |
| Result codes | `OPENTLV_ERR_NESTING` = 7 in `OPENTLV_RESULT_CATEGORY_MALFORMED_DATA`, and `OPENTLV_ERR_ALLOCATION` = 12, `OPENTLV_ERR_LIMIT` = 13 and `OPENTLV_ERR_DEPTH` = 15 in `OPENTLV_RESULT_CATEGORY_CAPACITY`, filling gaps in `opentlv_result_t`. The C++ `opentlv::result` adds `nesting`, `allocation`, `limit` and `depth`. |
| C enums | `opentlv_kind_t`: `OPENTLV_KIND_PRIMITIVE` = 0, `OPENTLV_KIND_CONSTRUCTED` = 1. `opentlv_event_kind_t`: `OPENTLV_EVENT_KIND_BEGIN` = 1, `OPENTLV_EVENT_KIND_ELEMENT` = 2, `OPENTLV_EVENT_KIND_END` = 3. |
| Callback type | `opentlv_classifier_classify_fn_t`, a pointer to `opentlv_result_t (void *, const opentlv_tag_t *, opentlv_kind_t *)`. |
| `opentlv_classifier_t` | `opentlv_classifier_classify_fn_t classify`, `void *context` |
| `opentlv_event_t` | `opentlv_event_kind_t kind`, `size_t depth`, `size_t offset`, `opentlv_element_t element` |
| `opentlv_frame_t` | `size_t start`, `size_t end` |
| IO Tree Reader functions | `opentlv_tree_reader_init(opentlv_tree_reader_t *, const uint8_t *, size_t, const opentlv_fixed_format_t *, const opentlv_classifier_t *, opentlv_frame_t *, size_t)`, `opentlv_tree_reader_next(opentlv_tree_reader_t *, opentlv_event_t *)`, `opentlv_tree_reader_next_with_diagnostic(opentlv_tree_reader_t *, opentlv_event_t *, opentlv_diagnostic_t *)` and `opentlv_tree_reader_skip(opentlv_tree_reader_t *)`. |
| `opentlv_tree_reader_t` | `const uint8_t *data`, `size_t size`, `size_t pos`, `opentlv_fixed_format_t format`, `opentlv_classifier_t classifier`, `opentlv_frame_t *frames`, `size_t capacity`, `size_t depth` |
| IO Tree Writer functions | `opentlv_tree_writer_init(opentlv_tree_writer_t *, uint8_t *, size_t, const opentlv_fixed_format_t *, const opentlv_classifier_t *, opentlv_frame_t *, size_t)`, `opentlv_tree_writer_write(opentlv_tree_writer_t *, const opentlv_event_t *)`, `opentlv_tree_writer_write_with_diagnostic(opentlv_tree_writer_t *, const opentlv_event_t *, opentlv_diagnostic_t *)` and `opentlv_tree_writer_finish(const opentlv_tree_writer_t *)`. |
| `opentlv_tree_writer_t` | `uint8_t *data`, `size_t capacity`, `size_t pos`, `opentlv_fixed_format_t format`, `opentlv_classifier_t classifier`, `opentlv_frame_t *frames`, `size_t frame_capacity`, `size_t depth` |
| C++17 headers | `<opentlv/tlv.hpp>` includes `opentlv/core/structure.hpp`, `opentlv/io/reader/tree_reader.hpp` and `opentlv/io/writer/tree_writer.hpp`. |
| C++17 Core | `kind`, `event_kind`, `event`, `frame` (an alias of `opentlv_frame_t`), `frame_workspace` and `classifier`, with `to_c` and `from_c` for every type except the workspace, and `classify(const classifier &, tag_view, kind &)`. |
| C++17 IO | `tree_reader` with `init`, `next`, `skip`, `position`, `depth` and `format`, and `tree_writer` with `init`, `write`, `finish`, `position`, `depth` and `format`. Neither can be copied or moved. |
| Document headers | `opentlv/document/document.h`, `opentlv/document/encode.h`, `opentlv/document/export.h` and `opentlv/document/import.h`. The C umbrella does not include them. |
| C++17 Document | `<opentlv/document/document.hpp>` exposes the move-only `document` owner and the borrowed `document_node` and `const_document_node` handles for [navigation and metadata access](document-cpp.md#traversal-lookup-and-node-access). |
| Document types | Opaque `opentlv_document_t`, `opentlv_document_node_t` and `opentlv_document_builder_t`. Callback types `opentlv_allocator_allocate_fn_t`, a pointer to `void *(void *, size_t)`, and `opentlv_allocator_release_fn_t`, a pointer to `void (void *, void *, size_t)`. |
| `opentlv_allocator_t` | `opentlv_allocator_allocate_fn_t allocate`, `opentlv_allocator_release_fn_t release`, `void *context` |
| `opentlv_document_options_t` | `opentlv_fixed_format_t format`, `opentlv_classifier_t classifier`, `const opentlv_allocator_t *allocator`, `size_t max_depth`, `size_t max_nodes`, `size_t max_size`, `uint32_t flags` |
| Document enum | `opentlv_document_flag_t`: `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS` = 1, a bit of `flags`. |
| `opentlv_document_source_location_t` | `size_t offset`, `size_t size` |
| Document functions | The 25 declarations in the [Document inventory](../tests/baselines/v0.2.0/document.h) cover lifecycle, navigation, editing, parsing, the builder, wire-backed edits, source locations, measuring and encoding. |

On x86-64, `opentlv_classifier_t` and `opentlv_frame_t` occupy 16 bytes and
`opentlv_event_t` occupies 56 bytes with the element at offset 24. On Win32 with
MSVC packing, the first two occupy 8 bytes. `opentlv_event_t` occupies 40 bytes,
and four bytes of padding place its element at offset 16 with eight-byte alignment.
`opentlv_tree_reader_t` and `opentlv_tree_writer_t` each occupy 11 pointer-sized
words, 88 bytes on x86-64 and 44 bytes on Win32. Their first four members
have the same offsets as in the corresponding flat cursor. IO exports 18
functions. `opentlv_allocator_t` occupies three pointer-sized words and
`opentlv_document_options_t` ten, with the classifier at word 3, the
allocator at word 5 and the flags at word 9. On x86-64 four bytes of
padding follow the flags. `opentlv_document_source_location_t` occupies two words.
The [C++17 signatures](../tests/baselines/v0.2.0/cpp_api.cpp) are compiled
by `abi-layout` alongside the v0.1.0 probe. The C++17 wrappers are inline and
add no exports. The [structural contracts](structural-io.md) describe the
behavior.

The installed `OpenTLV::document` target links Core publicly and uses IO
internally for the Tree Reader and Tree Writer. The symbol audit checks
its static definitions and shared exports against the 25 functions in the
[Document C inventory](../tests/baselines/v0.2.0/document.h). The header check
and `abi-layout` compile every signature. The package checks run a C99 tree
edit and a C++17 wire round trip with Document as their only direct link target.
On Linux x64 (GCC 15.2) and Windows x64 (MSVC 19.52), both package variants
passed those checks at the original and relocated prefixes, with 11 Core,
18 IO and 25 Document symbols matching the inventories.
The [Document contracts](document.md), the
[Document import contracts](document-import.md) and the
[Document encoding contracts](document-encode.md) describe the behavior.
