# CMake integration for the v0.4.0 candidate

## Build from source in a parent project

Put the OpenTLV source checkout in `vendor/opentlv` under the consumer
directory. In the [consumer project](../README.md#use-the-installed-package), replace the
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
