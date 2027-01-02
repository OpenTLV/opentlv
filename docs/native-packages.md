# Native package contract for v0.4.0

This specification fixes the inputs and acceptance checks for ten Release
archives of the modular library. The Windows and Linux builders each produce
and check four candidate archives. The macOS builder produces two for Apple
Silicon. Full CI runs two independent consumers per extracted archive and
binds all twenty results to the release inventory. Use headers, libraries and CMake metadata
from the same archive. Rebuild consumers when changing pre-1.0 releases. Each
release qualifies its own ABI.

## Release names

Run `python -B scripts/native_package_contract.py list` to print the archive
filename and its sole top-level directory. The directory is the install prefix.
It is the filename with the entire suffix in the last column removed.

| Target | Static archive | Shared archive | Suffix |
| --- | --- | --- | --- |
| windows-x64 | `opentlv-0.4.0-windows-x64-static.zip` | `opentlv-0.4.0-windows-x64-shared.zip` | `.zip` |
| windows-x86 | `opentlv-0.4.0-windows-x86-static.zip` | `opentlv-0.4.0-windows-x86-shared.zip` | `.zip` |
| linux-x64 | `opentlv-0.4.0-linux-x64-static.tar.gz` | `opentlv-0.4.0-linux-x64-shared.tar.gz` | `.tar.gz` |
| linux-arm64 | `opentlv-0.4.0-linux-arm64-static.tar.gz` | `opentlv-0.4.0-linux-arm64-shared.tar.gz` | `.tar.gz` |
| macos-arm64 | `opentlv-0.4.0-macos-arm64-static.tar.gz` | `opentlv-0.4.0-macos-arm64-shared.tar.gz` | `.tar.gz` |

## Use a downloaded package

Choose your OS, the architecture of the application and one linkage from the
table above. Download that archive from the [release assets](https://github.com/OpenTLV/opentlv/releases)
and `SHA256SUMS` from the same release. With GNU coreutils, run
`sha256sum --check --ignore-missing SHA256SUMS` in the download directory and
confirm that the selected filename reports `OK`. On macOS, compute the digest
with `shasum -a 256 <archive>` and compare the entry for that filename.
[Verify the archive's provenance](release-artifacts.md#verify-a-downloaded-release).
Extract it into any directory and set `prefix` to the absolute path of the
versioned directory inside it. Install CMake and a C99 or C++17 compiler.

| Application | Package selection and runtime requirements |
| --- | --- |
| Windows x64 or Win32 | Select the MSVC target matching the application. Both linkages use the dynamic Release CRT. Install the matching-architecture v14 redistributable at least as recent as `target.redist_min` in the manifest. For shared applications ship the five DLLs beside the executable or add the package's `bin` to `PATH`. |
| Linux x86-64 or AArch64 | Select the matching GCC/glibc package. Full CI executes both languages on the native architecture with glibc 2.28. Keep the shared objects together under `lib`. |
| Apple Silicon | Use the arm64 archive and Apple Clang. The dylibs target macOS 11.0 and resolve siblings through `@loader_path`. macOS 15 is the oldest runtime used in qualification. The receipt records the tested point release. |

Each archive includes a C99 BER application and a C++17 Document application.
In a POSIX shell, run both projects from outside the extracted tree.

```sh
for lang in c99 cpp17; do
  cmake -S "$prefix/share/OpenTLV/examples/$lang" -B "build-$lang" \
    -DCMAKE_PREFIX_PATH="$prefix" -DCMAKE_BUILD_TYPE=Release
  cmake --build "build-$lang" --config Release
  (cd "build-$lang" && ctest -C Release --output-on-failure)
done
```

On Windows use PowerShell and set `$prefix` to the extracted prefix. Select
`-A Win32` for the x86 package or `-A x64` for x64.

```powershell
$env:PATH = "$prefix/bin;$env:PATH"
foreach ($lang in 'c99', 'cpp17') {
    cmake -S "$prefix/share/OpenTLV/examples/$lang" -B "build-$lang" -A x64 "-DCMAKE_PREFIX_PATH=$prefix"
    cmake --build "build-$lang" --config Release
    ctest --test-dir "build-$lang" -C Release --output-on-failure
}
```

In your own CMake project call `find_package(OpenTLV 0.4.0 EXACT CONFIG REQUIRED)`
and link the modules you use. For example, `target_link_libraries(app PRIVATE
OpenTLV::ber OpenTLV::document)` works for both linkages. Each shared
application needs a runtime search path to the installed libraries.

## Build the Windows ZIPs

Use an x64-hosted Visual Studio developer command prompt with the v143
14.44.35207 toolset, Windows SDK 10.0.26100.0, Git, CMake 3.17 or newer,
Ninja, and Python with `jsonschema` 4.x. From the repository root, select the
x64 target and build both linkages. These commands use interactive `cmd.exe`.

```bat
call "%VSINSTALLDIR%VC\Auxiliary\Build\vcvarsall.bat" amd64 10.0.26100.0 -vcvars_ver=14.44.35207
for /f %S in ('git rev-parse HEAD') do python -B scripts\package_windows.py --arch x64 --source-sha %S --output-dir build\native-windows
```

In a fresh developer prompt, select Win32 and write its two ZIPs alongside them.

```bat
call "%VSINSTALLDIR%VC\Auxiliary\Build\vcvarsall.bat" amd64_x86 10.0.26100.0 -vcvars_ver=14.44.35207
for /f %S in ('git rev-parse HEAD') do python -B scripts\package_windows.py --arch x86 --source-sha %S --output-dir build\native-windows
```

The [Windows builder](../scripts/package_windows.py) checks out the selected
commit twice with LF line endings and builds Release with Ninja Multi-Config.
MSVC maps each temporary producer directory to the same relative path during
compilation. The linker and librarian use `/Brepro`. The builder fixes ZIP
member order, timestamps and permissions, then compares the two complete ZIPs.
Repeat comparisons use the same compiler patch, SDK, CMake, Ninja, Python and
zlib. The build log identifies these tools and prints the final SHA-256 digests.

Both linkages use the dynamic Release CRT. The manifest records the toolset
directory version and the compiler patch separately. Its redistributable floor
uses the corresponding v14 compiler build number for the target architecture.
MSVC uses its default target ISA, calling convention and packing. The installed
CMake targets supply module-specific import and compile definitions.

The [binary checks](../tests/check_windows_native.py) inspect every library's
machine type and public symbols, static-object CRT directives, DLL exports,
import-library records and runtime dependencies. After the producer trees are
gone, the builder moves each extracted prefix to a path containing a space,
checks all five Release imports and exact version selection, then builds and
runs both packaged examples. Full CI retains the verified candidates in the
`opentlv-native-windows-x64` and `opentlv-native-windows-x86` artifacts.

## Build the Linux archives

On an x86-64 Linux host, use Git, CMake 3.17+, Ninja, Python with
`jsonschema` 4.x, curl and GNU tar with bzip2 support. Run from the repository
root. Choose a toolchain directory on a Linux filesystem.

```sh
toolchain="$HOME/.cache/opentlv/linux-native-gcc"
bash .github/scripts/install-linux-native-toolchain.sh "$toolchain"
revision=$(git rev-parse --verify HEAD)
for arch in x64 arm64; do
  python3 -B scripts/package_linux.py --arch "$arch" --source-sha "$revision" \
    --toolchain "$toolchain" --output-dir build/native-linux
done
```

The [toolchain lock](../.github/linux-native-toolchain.lock) pins the conda-forge
GCC 13.4.0 compilers, binutils and both glibc 2.28 sysroots by SHA-256. The
[builder](../scripts/package_linux.py) checks the installed package identities,
GCC target triple and sysroot. Each manifest identifies its target sysroot
package and digest. The x64 build targets generic x86-64 and ARM64 targets
ARMv8-A. GCC's built-in link command lets the installed libraries use relative
runtime paths. GNU ar and ranlib use deterministic mode. The builder fixes tar
member order, permissions, ownership, timestamps and the gzip header before
comparing archives from two clean builds.
Full CI retains the four candidates in the `opentlv-native-linux` artifact.

The [ELF checks](../tests/check_linux_native.py) verify every static archive
member's machine type, the public symbol inventory, and each shared library's
SONAME, NEEDED entries and sibling lookup. The manifest's `glibc_min` is the
declared 2.28 floor. Its `glibc_required` is the highest required GLIBC symbol
version from the shipped shared objects, or from a linked C executable that
includes every object in all five static archives. A private or above-floor
requirement fails the build.

After both producer trees are removed, the builder moves each extracted prefix,
checks exact CMake version selection, resolves and links all five imported
targets, and repeats the ELF measurements. The x64 C probe runs with the
sysroot's glibc 2.28 loader. ARM64 receives cross-link and ELF checks on this
host. Full CI runs the independent C99 and C++17 consumers on native
x64 and ARM64 runners at the runtime floor and records their loaded libraries.

For source revision `7c510ba`, all four tarballs matched byte for byte between
the two builds. The highest required symbol versions for both linkages were
`GLIBC_2.14` on x64 and `GLIBC_2.17` on ARM64. Both x64 probes passed under
glibc 2.28. The static probe loaded zero OpenTLV shared objects and the shared
probe loaded all five from the relocated prefix.

## Build the macOS archives

On Apple Silicon, select Xcode 16.4 (build 16F6), which supplies Apple Clang
and the macOS 15.5 SDK. Use Git, CMake 3.17+, Ninja and Python 3.8+ with
`jsonschema` 4.x. Run from the repository root.

```sh
export DEVELOPER_DIR=/Applications/Xcode_16.4.app/Contents/Developer
python3 -B scripts/package_macos.py --source-sha "$(git rev-parse --verify HEAD)" \
  --output-dir build/native-macos
```

The [builder](../scripts/package_macos.py) targets arm64 and sets the minimum
deployment version to macOS 11.0. Each manifest identifies the source commit,
Apple Clang version, SDK, target and ABI flags. For reproducibility, keep
Xcode, CMake, Ninja, Python and zlib fixed. The builder sets `ZERO_AR_DATE`
for archive members and uses normalized tar and gzip metadata. It builds twice
in separate directories and compares the complete compressed archives.

The [Mach-O checks](../tests/check_macos_native.py) inspect the architecture
and minimum OS of every archive object and dylib and compare external symbols
to the five module API inventories. Each dylib uses an `@rpath` install name
and `@loader_path` for sibling lookup. After the producer trees are removed,
the builder checks all five relocated CMake imports and runs the packaged C99
BER and C++17 Document examples. Their dyld traces identify the loaded module
paths. Native CI retains both tarballs in `opentlv-native-macos-arm64`.
Binary inspection verifies the macOS 11.0 deployment target. Native consumer
qualification runs on macOS 15, the oldest tested runtime.

## Installed files and target interfaces

Install the Release configuration into an empty prefix using relative
`bin`, `lib`, `include` and `share` directories on every target. Package
the installed export from [CMakeLists.txt](../CMakeLists.txt). Each row
below contributes one compiled C library for either linkage. The
[module declarations](../cmake/modules.cmake) define header ownership and
link dependencies.

| Imported target | Public link dependencies | Additional requirements |
| --- | --- | --- |
| `OpenTLV::core` | None | Supplies the C++17 compile feature when C++ is enabled. |
| `OpenTLV::io` | Core | Fixed TLV readers and writers. |
| `OpenTLV::format_io` | Core | Exposes `OPENTLV_LINKED_FORMAT_IO` to select the compiled generic cursors. |
| `OpenTLV::ber` | Core | BER framing is independently linkable. |
| `OpenTLV::document` | Core | IO and Format IO are private implementation dependencies. Static imports propagate both as link-only dependencies. Shared builds resolve their runtime dependencies within the package. |

Each import supplies the relative public include root. Shared Windows imports
propagate the module's `OPENTLV_<MODULE>_API=__declspec(dllimport)`. Shared
GCC and Apple Clang builds expose the public C API with default visibility.
Static consumers use the ordinary declarations.

| Path below the prefix | Required contents |
| --- | --- |
| `include/opentlv/` | Every installed `.h` and `.hpp` from the exact revision, including both umbrellas, export macros and detail headers used by public headers. |
| `lib/cmake/OpenTLV/` | `OpenTLVConfig.cmake` (the target export), `OpenTLVConfig-release.cmake` (Release locations) and `OpenTLVConfigVersion.cmake`. |
| `lib/` | One library per module. Windows uses `opentlv_<module>.lib` for static archives or import libraries. Unix static archives use `libopentlv_<module>.a`. Linux shared linker names end in `.so`, macOS in `.dylib`. Include each actual library and every alias needed at link and load time. |
| `bin/` | Windows shared packages carry the five `opentlv_<module>.dll` files paired with their import libraries. |
| `share/licenses/OpenTLV/LICENSE` | The release's complete MIT license and copyright notice. Preserve source notices in headers and examples. |
| `share/OpenTLV/examples/` | Two standalone CMake projects, `c99/` with [ber.c](../examples/ber.c) and `cpp17/` with [document.cpp](../examples/document.cpp). Each contains its own `CMakeLists.txt`, enables only its language, requests the exact installed version, builds a Release executable and registers it with CTest. Link BER and Format IO for C99 and Document for C++17. |
| `opentlv-native.json` | UTF-8 manifest following the [version 1 JSON Schema](native-package-v1.schema.json). |

## Build identity and inventory

Build from a fresh checkout of the expected full Git commit. The builder
records `git rev-parse --verify HEAD`, requires an empty
`git status --porcelain --untracked-files=all` before the build and stages
outside the source tree. Use an empty build directory and verify source
cleanliness again after installation. Record the resolved revision, toolchain
and clean-tree checks in build provenance. The archive verifier takes the
expected SHA from the release candidate or verified provenance.

The schema fixes the version, five OS/architecture pairs, compiler families,
linkages and Release configuration. Record the actual C compiler version and
the platform fields below. `abi.c_flags` and `abi.link_flags` are ordered
argument lists of effective ABI-relevant settings, including target CPU/ISA,
calling convention, structure packing, visibility, defines and runtime
selection when set. Use toolchain defaults for packing and calling convention,
and the generic ISA for the selected architecture. Keep machine-local paths
out of the flags. Record toolchain/sysroot identities separately. Set
`BUILD_SHARED_LIBS` to `ON` for shared and `OFF` for static across all modules.

`files` maps each prefix-relative POSIX path to its member type and lowercase
SHA-256 digest. Hash raw bytes for a regular file. For a Unix library symlink,
also record its literal same-directory basename in `target` and hash the UTF-8
bytes of that name with no newline. All aliases for a module must resolve to
one regular file. Omit directories and the manifest itself from `files`.
The external release checksum covers the entire archive, including the
manifest. Reject duplicate JSON keys, duplicate members, unexpected paths or
types, missing payload and digest mismatches. Produce sorted member paths,
stable JSON key order and normalized archive metadata. Repeat the build with
the same revision and pinned tools in a second path and compare archive bytes.

## Target baselines and binary checks

These are qualification requirements. Publish a baseline as supported only
after the corresponding native consumers pass. A higher observed requirement
fails qualification and requires a rebuild or an explicit contract revision.

| Target | Build requirement | Evidence to collect |
| --- | --- | --- |
| Windows x64 / x86 | MSVC v143 Release, respectively x64 / Win32, dynamic release CRT (`/MD`, `MultiThreadedDLL`) for both linkages. Record the precise toolset, Windows SDK and minimum matching-architecture v14 redistributable version. Require a redistributable at least as recent as the build tools used. | Use `dumpbin /headers` on every DLL and COFF archive member. Expect AMD64 (8664, PE32+ for images) or I386 (14C, PE32). Check static object CRT directives with `/directives`, DLL exports with `/exports`, import-library symbols with `/linkermember` and actual images with `/dependents`. Resolve each import to its matching DLL. Reject Debug CRTs. |
| Linux x64 / arm64 | GCC with a pinned glibc 2.28 baseline sysroot for each target. Record its immutable image digest or distribution package identity in `sysroot_id`. | Use `readelf -h` on all library objects for little-endian ELF64, x86-64 or AArch64. Inspect `readelf -d`, `--dyn-syms` and `--version-info` on linked artifacts. Record the greatest **required** numeric `GLIBC_*` symbol version as `glibc_required` (null if none). Include a C probe linked against all modules for static archives, whose relocatable objects generally have no version-needs section. Fail on GLIBC_PRIVATE or any requirement above 2.28. Verify SONAMEs, NEEDED names, alias targets and sibling lookup via `$ORIGIN` for dependent shared modules. Run on the declared runtime floor. |
| macOS arm64 | Apple Clang, Apple Silicon, `CMAKE_OSX_ARCHITECTURES=arm64` and `CMAKE_OSX_DEPLOYMENT_TARGET=11.0`. Record the SDK version separately. | Check thin ARM64 Mach-O slices in each dylib and static archive member with `lipo -archs` and `otool -hv`. Read the minimum OS from `LC_BUILD_VERSION` or the deployment load command in `otool -l`. Check exported C symbols with `nm -gU`, dylib IDs with `otool -D` and dependency names with `otool -L`. Require relocatable `@rpath` install IDs and resolve packaged dependencies through `@loader_path` or a verified relative run path. Run both consumers on Apple Silicon with macOS 15 and record the actual OS version. |

For static archives inspect external definitions in the member symbol tables.
Compare all five modules' C exports to the reviewed
[API inventories](../tests/check_symbols.py). For shared builds, inspect every
module's load dependencies and the final consumer's resolved paths in addition
to the link interface.

## Validate one candidate

Use the verifier and public header inventory from the candidate revision,
Python 3.8+ and a `jsonschema` 4.x installation supporting Draft 2020-12.
The schema library is a verifier dependency. Run the contract fixtures with
`python -B -m unittest discover -s tests -p test_native_package_contract.py`.
Before extraction, verify the candidate archive.

```sh
python -B scripts/native_package_contract.py verify "$archive" --source-sha "$candidate_sha"
```

The checker verifies names, archive root, manifest, file inventory, digests
and library links. Record the binary inspection above separately. Compare the
installed headers, examples and license against the candidate source. Verify
the external archive SHA-256 against the qualified release bytes.

1. Extract the archive, then move its prefix to a fresh path containing a
   space. Make the producer checkout, build and staging directories unavailable.
   Start with empty consumer build directories and no other OpenTLV installation
   on the compiler or loader paths.
2. Configure each packaged example with `-DCMAKE_PREFIX_PATH=<moved-prefix>`
   and `-DCMAKE_BUILD_TYPE=Release`. Disable CMake user and system package
   registries. Require `find_package(OpenTLV 0.4.0 EXACT CONFIG REQUIRED)`.
   Check that `OpenTLV_DIR` and all five imported Release locations, include paths
   and Windows import-library locations resolve inside the moved prefix.
   Verify target types, definitions and link edges against the table above.
   In a fresh configure, a request for `0.3.0 EXACT` restricted to that
   prefix must fail specifically at package version selection.
3. Build each project with `cmake --build <build> --config Release` and run
   `ctest -C Release --output-on-failure` in its build directory. Use the
   moved prefix's `bin` on Windows for shared DLL lookup. On Unix verify the
   consumer run path and packaged sibling resolution with a clean loader
   environment. Capture resolved module paths using the Windows module list,
   Linux program headers or the macOS dyld image list. Every loaded
   OpenTLV module must come from the moved prefix. A static consumer must
   load zero OpenTLV modules dynamically.
4. Record the archive digest, expected commit, target machine and runtime,
   inspection output and separate native C99 and C++17 exit statuses. Exercise
   Fixed TLV, BER and Document from each language during qualification.
   Cross-compilation alone supplies no execution result. The release gate
   requires 20 passing consumer results across ten immutable archives.
