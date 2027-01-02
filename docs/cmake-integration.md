# CMake integration for the v0.4.0 candidate

## Use the installed package

For a minimal C99 consumer, put the [C99 writer](../examples/write.c) and this
`CMakeLists.txt` in the same directory. Link `OpenTLV::io` for the reader
and writer. IO also links Core. Link `OpenTLV::core` directly for format
descriptors, Fixed TLV operations, size calculations and result codes. For
compiled generic cursors, see [linking `OpenTLV::format_io`](#link-generic-cursors).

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

## Use Document from an installed package

For an owned tree, link `OpenTLV::document`. C99 callers include
`<opentlv/document/document.h>`, with `import.h` for parsing and `encode.h`
for serialization from the same directory. C++17 callers include
`<opentlv/document/document.hpp>` for the owner and node handles.

Place the [C++17 example](../examples/document.cpp) beside this `CMakeLists.txt` and use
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

See [Document ownership and invalidation](document-cpp.md#ownership-and-invalidation)
for allocator lifetimes, borrowed node handles and the effects of edits.

## Use the build-tree package

Build OpenTLV, then configure the consumer with
`-DOpenTLV_DIR=/absolute/path/to/build`. The same `find_package` and target
names work before installation. Keep the OpenTLV source and build directories
in place. On Windows, put the directory containing the built DLLs on `PATH`
when running a shared-library consumer.

## Build from source in a parent project

Put the OpenTLV source checkout in `vendor/opentlv` under the consumer
directory. In the [consumer project](#use-the-installed-package), replace the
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
`URL "/absolute/path/to/opentlv-<version>-source.tar.gz"`. For a remote archive,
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

## Link generic cursors

Generic cursor users can link `OpenTLV::format_io` to share the compiled
implementation used by Document. The target selects the linked declarations
in both C99 and C++17. These resolve to `opentlv_linked_format_*` symbols.
Linking only `OpenTLV::io` keeps the generic cursor
definitions in the headers. Both modes can coexist in one program. At a
boundary between translation units built in different modes, exchange C
cursor structs or views. The C++ cursor classes have a distinct type
identity in linked mode so their inline methods call the selected backend.
