# OpenTLV

OpenTLV is a C99 library under development for processing type-length-value
(TLV) data. Include `<opentlv/tlv.h>` in C99 or `<opentlv/tlv.hpp>` in C++17 to
[read fixed TLV elements](docs/fixed-tlv.md#reading-elements),
[write them into caller-provided buffers](docs/fixed-tlv.md#writing-elements),
convert fixed-width lengths, and measure encoded sizes.
The [fixed TLV data model](docs/fixed-tlv.md) gives the wire layout and size
limits. [Result categories and diagnostics](docs/fixed-tlv.md#result-categories-and-diagnostics)
show how to locate an incomplete field or size a write retry. The
[error-handling contract](docs/error-handling.md) covers result propagation,
failure state and recovery across Core, IO and Document.
The [architecture guide](docs/architecture.md)
describes the Core, IO and Document modules, buffer ownership, API stability, and how
to check the headers. The [structural contracts](docs/structural-io.md)
define the events exchanged by the [Tree Reader](docs/structural-io.md#reading-nested-elements)
and [Tree Writer](docs/structural-io.md#writing-nested-elements).
The [Document contracts](docs/document.md) define the owned,
editable tree of nodes, its allocator, limits and node handles. The
[Document import contracts](docs/document-import.md) define how a document
is parsed from framed input or built from structural events, and the
[Document encoding contracts](docs/document-encode.md) how it is measured
and encoded.

The C++17 umbrella exposes typed views, Fixed TLV configuration,
structural events, and the flat and tree readers and writers in the
`opentlv` namespace. The [C++ API guide](docs/cpp-api.md) covers buffer
lifetimes, reading and writing streams, nested elements, and using
diagnostics to locate a partial field or size a write. The
[naming conventions](NAMING.md) explain how C and C++ names are formed.

OpenTLV supports Fixed TLV and BER. Link `OpenTLV::ber` for
[reading](docs/ber-reading.md) and [writing](docs/ber-writing.md) definite
elements and indefinite constructed values with generic flat or tree cursors. The descriptor owns the caller's limits.
The reader borrows the input and uses caller-supplied traversal frames.
[Document import](docs/document-import.md#ber-container-forms-and-source-spans)
owns the tree and preserves each container form for editing and serialization.

The [v0.4.0 BER contract](docs/ber-v0.4.md) specifies mixed
definite and indefinite framing. The [migration guide](docs/ber-migration.md)
covers source, ABI and encoding changes. See the [candidate verification report](docs/release-verification-v0.4.0.md) for tested framing rules and limits.

The [generic format contract](docs/generic-format-contract.md) defines the
format operations used by Core, IO and Document. A custom format can supply
variable-width identifiers, measured framing and intrinsic classification.

## Build and install

Run these commands from the v0.4.0 candidate checkout. For the released v0.3.0
archive and its matching instructions, see the [release artifact guide](docs/release-artifacts.md).

Build the libraries with CMake 3.15 or newer and a C99 compiler. Replace
`/path/to/opentlv` with the absolute path where you want to install the package.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
cmake --install build --config Release --prefix "/path/to/opentlv"
```

The default build produces static libraries. For shared libraries, add
`-DBUILD_SHARED_LIBS=ON` to the configure command. On Windows, add the
installation's `bin` directory to `PATH` when running a shared-library consumer.

## Run the tests

Build the Core, IO, Document and integration suites with a C99 compiler, a C++17
compiler and CMake 3.18 or newer. The first test configure downloads GoogleTest.

```sh
cmake -S . -B build-debug -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug --config Debug
cd build-debug
ctest -C Debug --output-on-failure
cd ..
```

The [testing guide](docs/testing.md) covers offline setup, CTest filters and
reports, sanitizers, coverage and fuzz reproduction. It also explains how to
run the [formatting and static analysis checks](docs/testing.md#formatting-and-static-analysis).
The [compiler and architecture
matrix](docs/testing.md#compiler-and-architecture-matrix) lists the supported
configurations for Core, IO and Document. The [API and ABI guide](docs/api-abi.md#additions-for-v020)
records the v0.2.0 interfaces and native layouts and explains how to check the v0.1.0 baseline.
The [benchmark workload catalog](docs/testing.md#benchmark-workload-catalog)
provides equivalent C99 and C++17 inputs. The [Google Benchmark runner](docs/testing.md#runtime-and-throughput)
measures Core and IO latency and throughput and writes JSON reports.
The [allocation and footprint checks](docs/testing.md#heap-allocation-and-binary-size)
measure heap use during those calls and report the sizes of libraries and linked programs.
The [performance baseline](docs/performance-baseline.md) explains how to reproduce
the CI comparison and read the instruction-count, size and timing results.

## Run the examples

After installing OpenTLV, run these commands from the repository root with
a C99 and a C++17 compiler. Use the same installation prefix as above.

```sh
cmake -S examples -B build-examples -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=/path/to/opentlv"
cmake --build build-examples --config Release
cd build-examples
ctest -C Release -V
```

Both writers encode the tag `12 34` and a three-byte payload. The C++ reader
decodes the same seven wire bytes. Both tree examples encode a constructed
`20` element that contains `01` with the payload `AA` and an empty `02`, then
read it back and print its events. The Document examples parse two occurrences
of tag `01` followed by an empty `02`. They navigate to the second occurrence,
erase it in C or replace its payload in C++, and print the edited wire bytes.

| Example | Output |
| --- | --- |
| [C99 writer](examples/write.c) | `12 34 00 03 AA BB CC` |
| [C++17 writer](examples/write.cpp) | `12 34 00 03 AA BB CC` |
| [C++17 reader](examples/read.cpp) | `tag 12 34, value AA BB CC` |
| [C99 tree writer and reader](examples/tree.c) | `begin 20, element 01 AA, element 02, end 20` |
| [C++17 tree writer and reader](examples/tree.cpp) | `begin 20, element 01 AA, element 02, end 20` |
| [C99 Document erase](examples/document.c) | `01 01 AA 02 00` |
| [C++17 Document replace](examples/document.cpp) | `01 01 AA 01 01 CC 02 00` |

## Use the installed package

For a minimal C99 consumer, put the [C99 writer](examples/write.c) and this
`CMakeLists.txt` in the same directory. Link `OpenTLV::io` for the reader
and writer. IO also links Core. Link `OpenTLV::core` directly for just the
fixed TLV model, size calculations and result codes.

For an owned tree, link `OpenTLV::document`. C99 callers include
`<opentlv/document/document.h>`, with `import.h` for parsing and `encode.h`
for serialization from the same directory. C++17 callers include
`<opentlv/document/document.hpp>` for the owner and node handles.

```cmake
cmake_minimum_required(VERSION 3.15)
project(example LANGUAGES C)

find_package(OpenTLV 0.4.0 EXACT CONFIG REQUIRED)
add_executable(example write.c)
set_target_properties(example PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)
target_link_libraries(example PRIVATE OpenTLV::io)
```

The candidate installs the `0.4.0` CMake package. Point `CMAKE_PREFIX_PATH`
at the installation built from the same checkout. Omit `0.4.0 EXACT` to
accept the package at the selected prefix regardless of version.

From the consumer directory, configure with the installation prefix and build
the executable.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=/path/to/opentlv"
cmake --build build --config Release
```

The targets supply the public include directory and request C++17 for C++
compilation. A C99 project can include `<opentlv/tlv.h>` with only the C
language enabled. A C++ project can use the same targets with module headers
such as `<opentlv/io/writer/writer.hpp>` and `<opentlv/io/reader/tree_reader.hpp>`
or the umbrella `<opentlv/tlv.hpp>`.

Generic cursor users can link `OpenTLV::format_io` to share the compiled
implementation used by Document. The target selects the linked declarations
in both C99 and C++17. These resolve to `opentlv_linked_format_*` symbols.
Linking only `OpenTLV::io` keeps the generic cursor
definitions in the headers. Both modes can coexist in one program. At a
boundary between translation units built in different modes, exchange C
cursor structs or views. The C++ cursor classes have a distinct type
identity in linked mode so their inline methods call the selected backend.

### Use Document from an installed package

Place the [C++17 example](examples/document.cpp) beside this `CMakeLists.txt` and use
the consumer build commands above. The exported target supplies its link
dependencies for both static and shared builds.

```cmake
cmake_minimum_required(VERSION 3.15)
project(document_example LANGUAGES CXX)

find_package(OpenTLV 0.4.0 EXACT CONFIG REQUIRED)
add_executable(document-example document.cpp)
set_target_properties(document-example PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(document-example PRIVATE OpenTLV::document)
```

Document owns each identifier and primitive payload. The Fixed examples
supply tag and length widths and a classifier that identifies containers.
Generic callers supply a [home format](docs/document.md#home-format-and-editing)
and can measure the same tree for other destinations. The examples use
primitive roots, so parsing and encoding need zero workspace frames. For
nested data, supply one frame per open constructed node.

A null allocator selects `malloc` and `free`. For a custom allocator, supply
both callbacks and keep their context and the classifier context alive through
destruction. C callers release the tree with `opentlv_document_destroy`. In
C++17 the move-only owner releases it on scope exit. Node handles and element
views borrow from that tree. See the [ownership and invalidation table](docs/document-cpp.md#ownership-and-invalidation)
for the effects of edits, moves and destruction.

Check each result before using its output. Navigation reports success with a
null node at the end of a sibling sequence. A failed edit preserves existing
handles and views. Document returns result codes alone. For field offsets
during parsing, use a Tree Reader with diagnostics and feed its events to the
[Document builder](docs/document-import.md). MSVC C has no strict C99 mode
and can accept discarded results without a warning. The same explicit checks
apply there. See the [compiler portability policy](docs/compiler-portability.md)
and [error-handling contract](docs/error-handling.md).

## Use the build-tree package

Build OpenTLV, then configure the consumer with
`-DOpenTLV_DIR=/absolute/path/to/build`. The same `find_package` and target
names work before installation. Keep the OpenTLV source and build directories
in place. On Windows, put the directory containing the built DLLs on `PATH`
when running a shared-library consumer.

## Build OpenTLV as a dependency

Put the OpenTLV source checkout in `vendor/opentlv` under the consumer
directory. In the consumer's `CMakeLists.txt` above, replace the
`find_package` line with either of these alternatives.

With `add_subdirectory`, the checkout builds as a subproject.

```cmake
add_subdirectory(vendor/opentlv)
```

With `FetchContent`, set `SOURCE_DIR` to use the same checkout offline.

```cmake
include(FetchContent)
FetchContent_Declare(opentlv SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/opentlv")
FetchContent_MakeAvailable(opentlv)
```

To build from a source archive, replace `SOURCE_DIR` and its path with
`URL "/absolute/path/to/opentlv-0.4.0-rc.1-source.tar.gz"`. For a remote archive,
supply its URL and expected `URL_HASH SHA256=<digest>`.

Configure and build the consumer from its directory.

```sh
cmake -S . -B build-source -DCMAKE_BUILD_TYPE=Release
cmake --build build-source --config Release
```

Both modes build static libraries by default. Add `-DBUILD_SHARED_LIBS=ON`
when configuring the consumer for shared libraries. On Windows, add the
directory containing the built OpenTLV DLLs to `PATH` before running the
executable. To build OpenTLV's tests as part of the parent build, add
`-DOPENTLV_BUILD_TESTS=ON`. To discover them with CTest from the parent
build directory, call `include(CTest)` with `BUILD_TESTING=ON` or call
`enable_testing()` in the top-level project before adding OpenTLV.

## Contributing

Run the [contributor checks](docs/quality.md) to reproduce CI formatting,
analysis and contract tests locally, compare performance, and collect the
Full CI evidence for a release.

For a bug, proposal, or maintenance task, start with the
[issue chooser](https://github.com/OpenTLV/opentlv/issues/new/choose).
Follow the shared [contribution guidelines] for branch names, commit messages,
pull requests, labels, and changelog entries. The [code of conduct] applies
to project discussions and reviews.

Ask usage questions in [OpenTLV Q&A] or consult the [support guide].
Report a suspected vulnerability privately through the [security policy].

The [repository governance record](docs/governance.md) describes how changes
reach `main` and which GitHub settings maintainers have verified.
Notable changes are listed in the [changelog](CHANGELOG.md).

## License

OpenTLV is distributed under the [MIT License](LICENSE).

[contribution guidelines]: https://github.com/OpenTLV/.github/blob/main/CONTRIBUTING.md
[code of conduct]: https://github.com/OpenTLV/.github/blob/main/CODE_OF_CONDUCT.md
[OpenTLV Q&A]: https://github.com/OpenTLV/opentlv/discussions/categories/q-a
[support guide]: https://github.com/OpenTLV/.github/blob/main/SUPPORT.md
[security policy]: https://github.com/OpenTLV/opentlv/security/policy
