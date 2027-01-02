# OpenTLV

**OpenTLV is a C99 library with C++17 headers for reading, writing and editing binary type-length-value (TLV) messages.**

[![Build status on main](https://github.com/OpenTLV/opentlv/actions/workflows/main.yml/badge.svg?branch=main)](https://github.com/OpenTLV/opentlv/actions/workflows/main.yml)
· [Releases](https://github.com/OpenTLV/opentlv/releases)
· [Documentation](docs/architecture.md)

## Why OpenTLV?

Fixed TLV, BER-TLV and custom wire formats share the same reader and writer
APIs. With a format that supports nested elements, you can traverse the message
in place or import it into a Document to edit it.

## Quick start

The [C99 writer](examples/write.c) and [C++17 reader](examples/read.cpp)
use the same Fixed TLV format. The writer prints `12 34 00 03 AA BB CC`.
The length field is big-endian, so `00 03` means three payload bytes.

| Tag | Length | Payload |
| --- | --- | --- |
| `12 34` | `00 03` | `AA BB CC` |

The C99 writer packs the tag and payload into the caller's buffer.

```c
const uint8_t tag[] = {0x12, 0x34};
const uint8_t value[] = {0xAA, 0xBB, 0xCC};
const opentlv_fixed_format_t format = {{sizeof tag}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
const opentlv_element_t element = {{tag, sizeof tag}, {value, sizeof value}};
uint8_t wire[16];
size_t written;

opentlv_result_t result = opentlv_element_write(wire, sizeof wire, &format, &element, &written);
```

On success, `written` is the number of bytes emitted into `wire`.
The reader starts with those seven bytes in its own input array and prints
`tag 12 34, value AA BB CC`.

To run both programs, start at the root of a `main` checkout (the unreleased
v0.4.0 candidate). Use a POSIX shell or PowerShell, CMake 3.15 or newer with
CTest, and C99 and C++17 compilers. Build the examples against the local
build directory.

```sh
cmake -S . -B build-quick -DCMAKE_BUILD_TYPE=Release
cmake --build build-quick --config Release
cd build-quick
cmake -S ../examples -B examples "-DOpenTLV_DIR=$PWD" -DCMAKE_BUILD_TYPE=Release
cmake --build examples --config Release --target opentlv-write opentlv-read
cd examples
ctest -C Release -V -R '^opentlv-(write|read)$'
cd ../..
```

Look for the two output lines above in the verbose CTest log.

## Choose an API

- Use a [flat reader or writer](docs/fixed-tlv.md) to process one complete
  element at a time without allocating a tree. The reader lends you views
  into the input, so keep its bytes alive and unchanged while using them.
  The writer fills an output buffer you supply.
- Use [tree IO](docs/structural-io.md) to enter and leave nested containers.
  You supply the stack frames for open containers. This lets you inspect
  children or emit a hierarchy without allocating nodes.
- Use [Document](docs/document.md) when you need to keep or edit nodes.
  [Import](docs/document-import.md) copies identifiers and primitive payloads
  into allocated storage, so you can release the input. After edits,
  [measure and encode](docs/document-encode.md) the tree into your buffer.

Include `<opentlv/tlv.h>` in C99 or `<opentlv/tlv.hpp>` in C++17 for Core
and IO. See the [C++17 API guide](docs/cpp-api.md) for typed cursors and
[error handling](docs/error-handling.md) for result codes, offsets and recovery.

## Choose a wire format

- **[Fixed TLV](docs/fixed-tlv.md)** fits protocols with known tag and length
  widths. Choose the length byte order and, for nested input, supply a
  classifier that identifies containers.
- **BER-TLV** carries the primitive or constructed bit in the identifier.
  The released [v0.3.0 profile](docs/ber.md) accepts minimal definite
  lengths up to 65,535 payload bytes and tag numbers up to 16,383.
  The unreleased [v0.4.0 reader](docs/ber-reading.md) and
  [writer](docs/ber-writing.md) also support indefinite lengths for
  constructed elements. Primitive payloads stay opaque and require a
  definite length. See the [framing limits](docs/ber-v0.4.md#limits-and-workspace)
  and [migration guide](docs/ber-migration.md). Link `OpenTLV::ber`.
- **Custom formats** describe framing through a [C operation table](docs/format-core.md#custom-operations)
  or a [C++17 policy](docs/format-core.md#bind-a-c17-policy). Use one when
  your protocol needs different rules for decoding, measuring or writing an element.

## Build and install

For the **v0.3.0 release**, download the source archive and checksums from
the [release page](https://github.com/OpenTLV/opentlv/releases/tag/v0.3.0)
and follow the [v0.3.0 build instructions](https://github.com/OpenTLV/opentlv/blob/v0.3.0/README.md#build-and-install).

For the **unreleased v0.4.0 candidate**, use the commands below from the
root of the same checkout as the examples. To compile OpenTLV directly into
an application, see the [standalone C99 and C++17 guide](docs/amalgamation.md).
The [artifact guide](docs/release-artifacts.md) describes the candidate
source and amalgamation archives.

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

## Run the examples

After installing OpenTLV, run these commands from the repository root with
a C99 and a C++17 compiler. Use the same installation prefix as above.

```sh
cmake -S examples -B build-examples -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=/path/to/opentlv"
cmake --build build-examples --config Release
cd build-examples
ctest -C Release -V
cd ..
```

| Fixed TLV example | Output |
| --- | --- |
| [C99 writer](examples/write.c) | `12 34 00 03 AA BB CC` |
| [C++17 writer](examples/write.cpp) | `12 34 00 03 AA BB CC` |
| [C++17 reader](examples/read.cpp) | `tag 12 34, value AA BB CC` |
| [C99 tree writer and reader](examples/tree.c) | `begin 20, element 01 AA, element 02, end 20` |
| [C++17 tree writer and reader](examples/tree.cpp) | `begin 20, element 01 AA, element 02, end 20` |
| [C99 Document erase](examples/document.c) | `01 01 AA 02 00` |
| [C++17 Document replace](examples/document.cpp) | `01 01 AA 01 01 CC 02 00` |

For the candidate BER format, try the [C99 flat example](examples/ber.c)
or the [C++17 nested example](examples/ber.cpp).

## Integrate with CMake

- <a id="use-the-installed-package"></a>[Link a C99 reader or writer to the installed package](docs/cmake-integration.md#use-the-installed-package)
- [Choose a prebuilt package and run its C99 or C++17 example](docs/native-packages.md#use-a-downloaded-package)
- <a id="use-document-from-an-installed-package"></a>[Use the installed Document target from C++17](docs/cmake-integration.md#use-document-from-an-installed-package)
- <a id="use-the-build-tree-package"></a>[Use the package from a local build directory](docs/cmake-integration.md#use-the-build-tree-package)
- <a id="build-opentlv-as-a-dependency"></a>[Build OpenTLV as a dependency with your application](docs/cmake-integration.md#build-from-source-in-a-parent-project)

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

The [testing guide](docs/testing.md) covers offline setup, test filters,
sanitizers and coverage. See the [compiler matrix](docs/testing.md#compiler-and-architecture-matrix)
for supported targets and the [performance baseline](docs/performance-baseline.md)
for instruction counts, size and timing.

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
