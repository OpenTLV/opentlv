# Library architecture and public C API

OpenTLV provides C99 interfaces and [C++17 wrappers](cpp-api.md) for Fixed TLV,
BER-TLV and custom wire formats. Include `<opentlv/tlv.h>` or
`<opentlv/tlv.hpp>` for Core and IO. Include the
[Document headers](document.md) when you need an owned, editable tree.

## Modules and dependencies

**Core** defines borrowed byte views, framing operations and shared result
codes. A [format descriptor](format-core.md) tells Core how to decode one
element, classify its identifier, measure its size or emit its framing,
according to the capabilities the format declares.

- [Fixed TLV](fixed-tlv.md) uses configured tag and length widths. A caller
  supplies a classifier for structural traversal.
- The [BER adapter](ber-v0.4.md#fields) in `OpenTLV::ber` reads the kind
  from the identifier. Private field helpers handle variable-width identifiers
  and definite counts. The descriptor copies the caller's inclusive limits
  on identifier octets, content octets per element and nesting depth.
  The released [v0.3.0 profile](ber.md) required shortest definite lengths
  with at most two count octets. In the v0.4.0 candidate, the
  [reader](ber-reading.md) accepts padded definite counts of up to 126 octets
  when their value fits in 64 bits and meets the configured content limit.
  The [writer](ber-writing.md) emits the shortest definite length.
  Each constructed element can use a definite length or an indefinite length
  closed by an end-of-contents marker. Primitive elements require definite
  lengths. See the [migration guide](ber-migration.md) for caller changes.
- A [custom descriptor](format-core.md#custom-operations) borrows its
  operation table and context. Keep both alive at stable addresses through
  the last use by a cursor or Document.

**IO** uses the descriptor to advance a flat cursor by one complete element
or to read and write [structural events](structural-io.md#generic-format-cursors)
with caller-owned frames. A flat BER reader can skip a definite value by its
length and needs scan frames to find the end of an indefinite value. A tree
reader enters each container. For BER, the tree writer takes an exact content
size when opening a definite container and can open an indefinite container
before its size is known.

**Document** owns the identifiers, primitive payloads and tree structure. It
uses its [home format](document.md#home-format-and-editing) to track the
encoded size as nodes change.
[Import](document-import.md) reads structural events through IO and retains
the form of each BER container. [Encoding](document-encode.md) uses a tree
writer for the home format or a supported destination format. The
`OpenTLV::document` target links Core, IO and the compiled generic cursors
in `OpenTLV::format_io`. Core can also be used on its own.

Core defines the result codes, their categories and messages, and the
`opentlv_diagnostic_t` record. Validators can report a result without IO.
The reader and writer supply offsets and byte counts when they encounter
incomplete input or insufficient output capacity. The record contains only
scalar values, so callers can retain it after releasing their buffer.
See [result categories and diagnostics](fixed-tlv.md#result-categories-and-diagnostics).

| Foundation work | Public header location | Tracking issue |
| --- | --- | --- |
| Tag, length, value, fixed encoding and size bounds | `opentlv/core/` | [#5](https://github.com/OpenTLV/opentlv/issues/5) |
| Bounded input and read cursor | `opentlv/io/reader/` | [#6](https://github.com/OpenTLV/opentlv/issues/6) |
| Bounded output and write cursor | `opentlv/io/writer/` | [#7](https://github.com/OpenTLV/opentlv/issues/7) |
| Shared results and diagnostic details | `opentlv/core/` | [#8](https://github.com/OpenTLV/opentlv/issues/8) |

## Amalgamation composition

A selection names the same exported modules for C99 and C++17. Both use one
compiled C implementation. C++17 adds the wrappers for the public C API in
that selection. The following table gives the compiled closure, including
implementation dependencies.

| Requested modules | Compiled modules | Public API contributed by the request |
| --- | --- | --- |
| `core` | `core` | Views, results, Fixed TLV and generic format operations |
| `io` | `core`, `io` | Core and Fixed flat and tree cursors |
| `ber` | `core`, `ber` | Core, BER descriptor initialization and BER fields |
| `format_io` | `core`, `format_io` | Core and generic format cursors |
| `ber` + `format_io` | `core`, `ber`, `format_io` | Core, BER and generic cursors |
| `document` | `core`, `io`, `format_io`, `document` | Core and Document |
| Full (default) | All five modules | All five public APIs and their C++ wrappers |

For combined requests, take the union of their closures. Follow both public
and private links when assembling the C implementation. Public header roots
come from requested targets and their public dependencies. For example,
Document uses both cursor libraries privately. Requesting `document` and
`io` together also exposes the Fixed cursor API.

The [CMake module definitions](../cmake/modules.cmake) register each target
in `opentlv_module_targets` and assign its exported name. Read these
properties on each target.

| CMake property | Composition input |
| --- | --- |
| `SOURCES` | C implementation in target source order |
| `OPENTLV_PUBLIC_HEADERS` | C99 declaration roots (`.h`) and C++17 wrapper roots (`.hpp`) |
| `OPENTLV_DETAIL_HEADERS` | Installed include dependencies of implementations and wrappers, expanded where included |
| `OPENTLV_PRIVATE_HEADERS` | Implementation-only dependencies, including helpers shared across linked targets |
| `LINK_LIBRARIES`, `INTERFACE_LINK_LIBRARIES` | Direct compiled dependencies and public link interface. Static-library `LINK_ONLY` entries carry private link requirements. |
| `COMPILE_DEFINITIONS`, `INTERFACE_COMPILE_DEFINITIONS` | Definitions for the implementation and its consumers, including the configured shared-library visibility annotations |

Input paths are relative to the defining source directory. Register generated
C or header inputs in the same property as their checked-in counterparts,
using their absolute build-tree paths and the CMake `GENERATED` source
property. Generated headers follow the same layout under `include/` in the
build directory. The five libraries currently use checked-in inputs.
CMake's generated package configuration describes the installation.

Ownership follows use. The Fixed reader and writer helpers under
`src/core/internal/` belong to IO, the private variable-field helper belongs
to BER, and both use Core primitives. The Core C++ descriptor can wrap an
initialized C descriptor. The BER header supplies `opentlv::ber::init`.
The modular convenience headers `tlv.h` and `tlv.hpp` aggregate several
modules and are recorded separately in `opentlv_umbrella_headers`. Even
the full selection takes its public roots from the targets so that it
includes Document.

The compiled generic cursors publish `OPENTLV_LINKED_FORMAT_IO`. Their C
source defines `OPENTLV_DEFINE_FORMAT_IO` locally while including the cursor
implementation. Preserve that scope when composing C sources. The modular
headers also support inline cursor use. A standalone C++ wrapper calls the
same compiled C entry points as a C caller.

### Generate and verify a composition manifest

Configure a separate build directory with CMake 3.15 or later. An empty
`OPENTLV_AMALGAMATION_TARGETS` selects all modules. For a smaller selection,
pass a semicolon-separated list of exported names. Both `ber` and
`OpenTLV::ber` select the BER target.

```sh
cmake -S . -B ../opentlv-composition -DCMAKE_BUILD_TYPE=Release "-DOPENTLV_AMALGAMATION_TARGETS=ber;format_io"
cmake --build ../opentlv-composition --config Release --target opentlv_amalgamation
```

The target writes `opentlv.h`, `opentlv.c`, `opentlv.hpp` and the manifest
`opentlv-amalgamation.json`
under `amalgamation/Release/` in the build directory. The subdirectory follows
the selected configuration.
A single-configuration build with an empty build type writes directly under
`amalgamation/`. Generation uses CMake and reads the checkout's full Git
commit at build time. For an extracted source tree, supply its full commit
with `-DOPENTLV_AMALGAMATION_REVISION=<commit>`. The input digests identify
the files used, including local edits.

Manifest schema version 1 records the library version, revision, build
configuration and shared-library option. The `requested` names are unique
and sorted. In `resolved`, each dependency precedes its consumer. Each
`modules` entry records its direct public and private edges, compile
definitions and whether the selection exposes its public API. The `inputs`
array follows module order, then public headers, detail headers, private
headers and C sources in target order.

To verify an input, resolve its relative `path` against the source or build
directory named by `origin`, replace each CRLF pair with LF and compute
SHA-256 over those bytes, preserving the final newline if present. Compare
the lowercase hexadecimal digest with `sha256`. To verify the graph, walk
both dependency arrays from every requested module and compare the visited
set with `resolved`.

The target checks literal project includes in conditional branches and the
declared visibility of cross-module dependencies. It publishes the C pair, C++ header
and manifest after validation succeeds. The standard build and installation do not
invoke this target.

### Compile the standalone C99 pair

Copy the C pair beside the application. Include `"opentlv.h"` in each
consumer and compile `opentlv.c` once. For example, with the default static
configuration, a C99 compiler can build a single-file application with
`cc -std=c99 app.c opentlv.c -o app`.

The header exposes the requested modules and their public dependencies.
The implementation includes the private dependencies needed to link them.
For example, selecting `document` compiles the IO cursors used to import and
encode a tree. Add `io` or `format_io` to the selection to call those cursors
directly. The generator expands project includes at their use sites, keeps
standard includes and source notices, and embeds the MIT license in both
files. The pair carries the selected targets' build and interface definitions,
including their visibility annotations for a configured shared build.

### Compile a standalone C++17 application

Copy `opentlv.hpp` alongside the C99 pair from the same generation. Include
`"opentlv.hpp"` in each C++ translation unit. For a static composition and an
application split across `main.cpp` and `reader.cpp`, use these commands.

```sh
cc -std=c99 -c opentlv.c -o opentlv.o
c++ -std=c++17 main.cpp reader.cpp opentlv.o -o app
```

The header exposes the wrappers for the same public modules as `opentlv.h`.
Select `format_io` to use `opentlv::format_reader` or `opentlv::format_writer`.
The generated C header selects their compiled entry points for every translation
unit automatically. A Document-only selection exposes the Document wrapper and
keeps its cursor dependencies inside the C implementation.

## Public and private interfaces

C99 is the implementation baseline. C++17 callers can include the same C
headers. Each module header includes its prerequisites and has an
`OPENTLV_…_H` include guard. Headers declaring external functions wrap those
declarations in `extern "C"` under `#ifdef __cplusplus`. Compile the
implementation as C and link it using a compatible C ABI.

Public and private C names use the `opentlv_` root for functions and
types and `OPENTLV_` for enumerators and macros, as defined in the
[naming conventions](../NAMING.md). The umbrella header exposes
`OPENTLV_C_VERSION` and three portable attributes. Mark functions whose results
should be checked with `OPENTLV_NODISCARD`, intentionally unused declarations
with `OPENTLV_MAYBE_UNUSED`, and intentional fallthrough between switch cases
with `OPENTLV_FALLTHROUGH;`. OpenTLV reserves all three attribute names.
Predefining any of them before including the header is a compilation error.
The [compiler portability policy](compiler-portability.md) records the approved
inventory, fallback rules and compiler coverage.

Expose `include/` as the consumer include path. Keep each module's public
headers under `include/opentlv/<module>/`, implementations in
`src/<module>/`, and shared private headers in `src/<module>/internal/`.
Public headers may include standard headers and public dependencies.
Use `static` for file-local helpers. For shared-library builds, only
public symbols receive the owning module's `OPENTLV_<MODULE>_API` export
annotation. Private headers and symbols are outside the public API.

### C++ wrapper boundaries

Core and IO expose header-only C++17 wrappers in `opentlv`. Core owns
the value types and their [documented C conversions](cpp-api.md#types-and-c-interoperability).
Its `detail::structure_access` adapts events and classifiers, including
the private callback and context. Converting a classifier preserves the
callback and the address and lifetime requirements of its policy.

IO cursors own their native cursor records by value. Flat and tree
operations use `detail::diagnostic_access` to call the selected C function
directly, passing a null diagnostic when omitted and publishing the C
diagnostic on every return when requested. Readers publish a borrowed
element or event only on success. The [Document C++17 facade](document-cpp.md)
exposes a move-only owner and borrowed node handles.

Reusable wrapper helpers live in `include/opentlv/<module>/detail/` so
installed public headers can include them. These paths and names in
`opentlv::detail` are implementation details. The package checks compile
them in isolation and track them separately from the supported headers.

## Ownership contract

Fixed TLV Core and IO use caller-provided storage in both C99 and C++17.
They allocate no heap memory. Only Document allocates, through the
allocator chosen when a document is created. See
[Document allocation](document.md#allocation). The caller owns the buffers and controls
when to reuse or release them. A format descriptor only needs to survive
the one-shot operation or cursor initialization that receives it.

The [C ownership and lifecycle contracts](c-ownership-lifecycle.md) define
the shared rules for shallow views, caller-owned `init` objects,
library-owned `create` objects, copy and transfer semantics, failure cleanup,
and the public API audit. Use `destroy` for every successful Document or
builder creation, but use no `deinit` for current Core and IO objects: their
`init` functions acquire no library resource. The C++17 owner behavior for
callers is separate from the C storage contract and is documented in
[C++ ownership and lifetimes](cpp-api.md#ownership-and-lifetimes).

- **Views.** Copying a tag, encoded length, value or element descriptor, including
  converting it between C and C++, copies its pointers and counts. The source
  descriptor can go out of scope. Keep the backing bytes alive, at the same
  address and unchanged through the last use of any view.
- **Readers.** A successful read returns a zero-copy view. The tag points to the
  start of the element and the value points just past its header, even for an
  empty value. Keep the input alive, unchanged and at the same address while
  using any reader or returned view. Each reader stores its format and position
  by value. A view stays valid after the reader advances or goes out of scope.
  Copied Fixed readers advance independently. Reinitializing one binds it to a new
  stream while its copies and earlier views still refer to the original input.
- **Writers.** A writer stores its format by value and borrows a fixed-capacity
  buffer. Keep the buffer at the same address and writable through the last
  write. Each successful write copies the tag and payload into that buffer.
  The source descriptors and bytes need only survive the call. A copied C
  writer has its own position and shares the destination, so writes from the
  same position can overwrite one another. The C++17 writer disables copying
  and moving.
- **Tree cursors.** A Tree Reader or Tree Writer also borrows a caller-owned
  frame workspace and copies its classifier. The classifier's context, or
  the policy object behind a C++17 `opentlv::classifier`, must stay valid while
  the cursor uses it. The C++17 tree cursors disable copying and moving. See
  the [structural contracts](structural-io.md#depth-and-workspace).

### Aliasing and bounds

Reader and writer state must reside outside their respective buffers. For a
read, keep the output element and one-shot consumed count separate from each
other, the input bytes and the cursor. For a write, keep the source descriptors
and their bytes disjoint from the range being encoded. For an append, the
source element and its bytes must also be disjoint from the writer object.
The tag and payload may share source bytes. An append can also use bytes
from a committed prefix while writing into the suffix. Keep the written
count separate from the destination and the sources. An optional diagnostic
must occupy storage separate from the cursor, buffers, descriptors and counts.
For a length-field read, give the decoded length and consumed count separate
storage. For a length-field write, keep the written count outside the destination.
When reinitializing a C cursor, its own `format` member is a valid format input.

Value validation and element measurement inspect descriptors without reading
tag or payload bytes. An `opentlv_size_t` payload count is 64 bits. Before using
it to access memory, check that it fits both `size_t` and the actual buffer.
The caller supplies the readable or writable extent advertised by each IO buffer.

### Outputs and cursor position

The table applies to both APIs, including IO calls with diagnostics.

| C99 / C++17 operation | On success | On end or error |
| --- | --- | --- |
| `opentlv_value_init` / `make_value_view` | Store the supplied pointer and size, including the pointer supplied for an empty view. | Preserve the previous view. |
| Checked size conversion, addition, header and element measurement | Store the converted size, sum or encoded size. | Preserve the output count. |
| `opentlv_fixed_length_read` / `read_length` | Store the decoded length and set `consumed` to the field width. | On truncation, set `consumed` to the available byte count and preserve the length. Other errors preserve both. |
| `opentlv_fixed_length_write` / `write_length` | Set `written` to the field width. Encode exactly that many bytes when a destination is supplied. A null, zero-capacity destination queries the width. | Preserve every destination byte and `written`, including on short capacity. |
| Reader or writer initialization | Copy the format, bind the buffer and set the position to zero. Writer initialization preserves the buffer contents. | Preserve the previous cursor, including its buffer, format and position. |
| `opentlv_element_read` / `read`, `opentlv_reader_next` / `reader::next` | Return a borrowed element. The one-shot count or cursor advance covers exactly one complete element. | Preserve the element and the one-shot count or cursor position, including on truncation and end of input. |
| `opentlv_element_write` / `write` | Encode one complete element, set `written` to its size and preserve trailing bytes. | Preserve every destination byte. Short capacity sets `written` to the full required size, including for a null, zero-capacity destination. Other errors preserve `written`. |
| `opentlv_writer_write` / `writer::write` | Append one complete element at the current position and advance by its size. | Preserve the position and the entire destination, including the committed prefix and unused capacity. |

Each IO read or write refreshes a supplied diagnostic, even when other outputs
are preserved. It owns its scalar details and can outlive the buffer. For a
truncated read or short write, the offset is relative to the one-shot buffer
or the start of the cursor's buffer. Other results record the status with
`OPENTLV_DIAGNOSTIC_FIELD_NONE` and zero offset and counts.
See the [wire layout and diagnostic examples](fixed-tlv.md) and the
[contract test inventory](test-scenarios.md).

## Compatibility

The [v0.1.0 API and ABI baseline](api-abi.md) lists the Core and IO interfaces,
records the native layout assumptions and describes how to verify the exports.

Header paths, function signatures, public type layouts and documented
behavior form the public contract. Before 1.0, intentional breaking changes
must be identified in the pull request and changelog, with migration guidance
for callers. From 1.0 onward, preserve source compatibility and the public
C ABI within a major version on the same supported platform and ABI.
Removing an exported function or changing a public struct's layout requires
a new major version.

## Verification

The Core, IO, Document and integration suites link the production library
targets and exercise their public C interfaces. The Document suite also
reaches private node storage through a C99 test fixture. The Core and IO
suites also check the typed C++17 views, Fixed TLV operations, structural
types, and flat and tree readers and writers against the C implementation.
Test builds use GoogleTest to discover individual cases through CTest. The
[testing guide](testing.md) explains how to select a contract, reproduce CI
runs and read their reports.

Run `python tests/check_public_api.py` from the repository root with Python
3 and a GCC- or Clang-compatible toolchain. Set `CC` and `CXX` to select
the C and C++ compiler executables. To use Clang's Microsoft-compatible
driver, run `python tests/check_public_api.py --clang-cl clang-cl`.
The check gives each header its own translation unit and includes it twice
to exercise its dependencies and include guard. It checks public `.h` files
and C API attribute diagnostics in C99 and C++17. It also exercises C11,
C17 and C23 when the compiler provides those modes. Core headers compile
with only Core available, and Document headers with only Core and Document.
In C99, Core sources compile with only Core headers, and Document sources
with the public headers but without IO's private headers.
The documented [Document example](document.md#example),
[import example](document-import.md#example) and
[encoding example](document-encode.md#example) compile the same way in C99
and C++17. The [chunked import example](document-import.md#resuming-across-buffers)
uses the Tree Reader and compiles with every public header. All public `.hpp` headers must compile in C++17. Separate probes verify that including the
C++ umbrella in C++11 or C++14 reports the required standard.

Run the package checks with CMake, a native build tool, and C99
and C++17 compilers on the path.

```sh
python tests/check_cmake_package.py
python tests/check_cmake_package.py --shared
```

These Release checks build the production libraries with an unavailable
`CXX` compiler and FetchContent disconnected. Each C99 consumer build also
checks that CMake enabled only C. For release validation on Linux and Windows,
add `--check-symbols` to both commands to compare each installed library
with its [C ABI inventory](api-abi.md#visibility-and-verification).

The consumer projects build OpenTLV from the candidate checkout with
`add_subdirectory` and with `FetchContent`. Both enable the parent's tests
and check that OpenTLV's own test targets stay disabled. The package
consumers require `0.4.0 EXACT` and check that `find_package` rejects a
request for `0.3.0` at three locations.
They first build and run against the build tree. After installation the check
removes the temporary library source and build trees, then builds and runs
fresh consumers at the original prefix. It moves the installation and repeats
the same checks at the new prefix. The checks verify that the module
target types match the selected static or shared build. Each project links
separate executables to `OpenTLV::core`, `OpenTLV::io`, `OpenTLV::format_io` and `OpenTLV::document`
and runs them through CTest. The C Document consumer inserts and finds a root.
The C++ consumer parses and encodes a Fixed TLV element. A second IO executable is the C99 or C++17
[tree example](../examples/tree.c), built with strict warnings.
The C++17 IO consumer writes and reads an element using the module headers
and calls Core through IO's transitive dependency.

The checks disable GTest discovery in the consumer projects and look for test
artifacts in the install tree. They inspect installed CMake files for test
dependencies and paths to the source, build or original installation. They
also build the C99 IO and C++17 Document consumers from the
[CMake guide](cmake-integration.md) and compare
their output and the seven example programs' output with the
[README table](../README.md#run-the-examples). The two programs in the
[C++17 API guide](cpp-api.md) run against the relocated Core and IO targets.

The epic tracks behavioral test and coverage infrastructure in
[#10](https://github.com/OpenTLV/opentlv/issues/10),
CI workflows in [#11](https://github.com/OpenTLV/opentlv/issues/11), and
the usage guide and runnable examples in
[#12](https://github.com/OpenTLV/opentlv/issues/12).
