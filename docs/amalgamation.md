# Standalone OpenTLV

Extract the full amalgamation archive and change to its top-level directory
(`opentlv-0.4.0-amalgamation` for v0.4.0). It contains the complete static composition
in `opentlv.h`, `opentlv.c` and `opentlv.hpp`, the schema-versioned
`opentlv-amalgamation.json`, `LICENSE`, this guide as `README.md`, and the
two examples below. Compiling these files needs only a native toolchain.

## Compile and run the examples

Compile `opentlv.c` as C once per final program. Include `"opentlv.h"`
from C99 and `"opentlv.hpp"` from C++17 translation units. Link the same
C object into each executable. Linking modular OpenTLV libraries or a
second composition into that program can introduce duplicate definitions.
Use all three generated files from the same composition.

With GCC, run these commands from the extracted directory.

```sh
gcc -std=c99 -c opentlv.c -o opentlv.o
gcc -std=c99 -I. examples/write.c opentlv.o -o write-c
g++ -std=c++17 -I. examples/write.cpp opentlv.o -o write-cpp
./write-c
./write-cpp
```

With Clang, use the matching C and C++ drivers.

```sh
clang -std=c99 -c opentlv.c -o opentlv.o
clang -std=c99 -I. examples/write.c opentlv.o -o write-c
clang++ -std=c++17 -I. examples/write.cpp opentlv.o -o write-cpp
./write-c
./write-cpp
```

In a Visual Studio Developer Command Prompt, use MSVC's C11 mode for the
C99 sources and the C++17 driver mode for the wrapper.

```bat
cl /nologo /std:c11 /TC /c opentlv.c
cl /nologo /std:c11 /I. examples\write.c opentlv.obj /Fewrite-c.exe
cl /nologo /std:c++17 /EHsc /I. examples\write.cpp opentlv.obj /Fewrite-cpp.exe
write-c.exe
write-cpp.exe
```

Both programs encode the same Fixed TLV element and print `12 34 00 03 AA BB CC`.

## Generate from the source distribution

From the project checkout, use CMake 3.15 or later. When building from an
extracted source archive, also pass `-DOPENTLV_AMALGAMATION_REVISION=<full-commit>`
at configure time, using the commit recorded in the archive's tar header.
For the full composition, use the default empty selection.

```sh
cmake -S . -B build/full -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF
cmake --build build/full --config Release --target opentlv_amalgamation
cmake --install build/full --config Release --component amalgamation --prefix /path/to/install
```

The target writes the three generated files and manifest under
`build/full/amalgamation/Release/`. The optional component installs them
with the license under `share/OpenTLV/amalgamation/` by default. It is
available for full static compositions. The ordinary build and install
commands produce the modular libraries, headers and CMake package.

For a selective composition, generate the files locally in a separate
build directory. For example, combine BER framing with the generic cursors.

```sh
cmake -S . -B build/selected -DCMAKE_BUILD_TYPE=Release "-DOPENTLV_AMALGAMATION_TARGETS=ber;format_io"
cmake --build build/selected --config Release --target opentlv_amalgamation
```

The available modules are `core`, `ber`, `io`, `format_io` and `document`.
The generated headers expose the selected modules and their public
dependencies. The implementation also includes private dependencies. For
example, `document` exposes Core and compiles IO and Format IO internally.
Select those cursor modules explicitly to call their APIs directly.

The manifest records the library version, source commit, configuration,
requested modules, dependency closure and SHA-256 digest of each input
after CRLF-to-LF normalization. Each generated file carries the MIT license
and identifies the source paths it incorporates. Preserve the copyright
and license notices when redistributing the sources.

## Linked size

A selective composition reduces the code compiled into the C object. With
GCC or Clang on ELF, compile with `-ffunction-sections -fdata-sections`
and link with `-Wl,--gc-sections` to discard unreferenced sections. Adding
`-flto` at compile and link time can reduce size further at the cost of
link time and a compatible LTO toolchain. Measure the final executable with
the application, optimization level and linker used on the target.
