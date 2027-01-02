# Changelog

All notable changes to this project will be documented in this file.

The format is based on Keep a Changelog,
and this project adheres to Semantic Versioning.

## [Unreleased]

### Changed

- Added a [README quick start](README.md#quick-start) that runs the C99 writer and C++17 reader and explains the tag, length and payload in their example message. (#277)
- C++17 BER initialization now uses `opentlv::ber::init(format, limits)` from the BER header. Core-only consumers can use the generic descriptor independently. See the [migration guide](docs/ber-migration.md#rebuild-and-initialize). (#269)

- Sped up one-shot reads of definite-length BER elements. Decoding the five-byte fixture used 209 instructions, down from 426 in the initial v0.4.0 candidate. [Measurement details](docs/release-verification-v0.4.0.md#common-definite-read-compared-with-v030) (#259)
- BER consumers must rebuild against the 0.4.0 package. Padded definite lengths normalize on output. See the [migration guide](docs/ber-migration.md) and [candidate verification](docs/release-verification-v0.4.0.md). (#259)

### Added

- Qualify all ten native archives with relocated C99 and C++17 applications and bind their verified bytes to the twelve-archive release inventory. [Package selection and usage](docs/native-packages.md#use-a-downloaded-package) (#287)
- Added [Apple Silicon macOS packages](docs/native-packages.md#build-the-macos-archives) with reproducible static and shared tarballs, Mach-O checks and relocated C99 and C++17 examples. (#286)
- Added [Linux x64 and ARM64 native packages](docs/native-packages.md#build-the-linux-archives) with reproducible static and shared tarballs, glibc symbol-version checks and relocated CMake imports. (#285)
- Added [Windows x64 and Win32 native packages](docs/native-packages.md#build-the-windows-zips) with byte-for-byte rebuild checks, PE/COFF inspection and relocated static and shared consumer tests. (#284)
- Defined the [v0.4.0 native package contract](docs/native-packages.md) for ten archives, with a versioned build manifest, inventory verification and platform qualification requirements. (#283)
- Added a reproducible full amalgamation archive with standalone C99 and C++17 examples, release checksums and an optional CMake install component. [Build and install instructions](docs/amalgamation.md) (#274)
- Added [standalone consumer checks and footprint measurements](docs/amalgamation-validation.md) for Core, BER and full static linking, including separate section collection and LTO profiles. (#273)
- Generate `opentlv.hpp` for the selected modules and link C++17 callers to one compiled copy of `opentlv.c`. [Standalone C++17 instructions](docs/architecture.md#compile-a-standalone-c17-application) (#272)
- The amalgamation target generates `opentlv.h` and `opentlv.c` for the full library or a selected set of modules. Copy both files into a C99 project and compile `opentlv.c` once. [Standalone build instructions](docs/architecture.md#compile-the-standalone-c99-pair) (#271)
- Generate a reproducible [composition manifest](docs/architecture.md#generate-and-verify-a-composition-manifest) for selected modules with the `opentlv_amalgamation` CMake target. (#270)
- Added mixed BER Document import, per-node form edits, normalized forest and subtree encoding, and source spans through the matching EOC. (#258)
- Added checked BER sizing, flat append and nested writing with per-container definite or indefinite form, exact child budgets and caller-owned workspace. (#257)
- Added iterative BER flat and tree reading for definite and indefinite constructed values, with scoped end-of-contents, caller-supplied frames, transactional skip, prefix extension and source ranges. The C descriptor initializer now takes limits by pointer and copies them. (#256)
- Added allocation-free C99 and C++17 BER field operations for borrowed identifiers, checked 64-bit tag numbers and definite lengths with up to 126 count octets. (#255)
- Documented the proposed [v0.4.0 BER-TLV contract](docs/ber-v0.4.md),
  [breaking-change checklist](docs/ber-migration.md) and
  [validation baseline](docs/ber-baseline.md) for review. (#254)

## [0.3.0] - 2026-12-29

### Added

- C99 and C++17 callers can use a custom wire format for flat and nested IO and for Document import, editing, measurement and encoding. The existing Fixed TLV entry points remain available. (#205)
- The new `OpenTLV::ber` target supports a [bounded definite-length BER profile](docs/ber.md) with tag numbers up to 16383 and value lengths up to 65535 octets. Link `OpenTLV::format_io` for the compiled generic cursors. (#210)

### Changed

- Promote `0.3.0-rc.1` to stable with the same library sources and public headers. (#251)
- Shared-library deployments that use Document must also install the compiled format IO library. Existing v0.2.0 shared-library consumers passed the [binary compatibility checks](docs/release-verification-v0.3.0.md#released-binaries-against-the-implementation). (#212)
- Document retains wire-format identifiers and framing. In the measured Fixed TLV workload that parses 64 flat roots, instructions increased by 8.6% and peak requested storage by 23.0%. Allocation requests stayed at 65. [Performance comparison](docs/release-verification-v0.3.0.md#performance-and-interoperability) (#212)

## [0.3.0-rc.1] - 2026-12-28

### Fixed

- Raised the time limit of the Linux CI job from 15 to 25 minutes, so Memcheck no longer cancels Full CI and Release runs near the limit. (#222)
- Pass the release App and tag-signing keys to the publication workflow so it can authenticate and sign the release tag. (#249)

### Changed

- Generic Document nodes retain format identifiers and framing information. In the measured Fixed TLV `parse/flat64` workload, instructions increased by 8.6% and peak requested storage by 23.0%, with 65 allocation requests on both revisions. See the [performance comparison](docs/release-verification-v0.3.0.md#performance-and-interoperability). (#212)
- Stage signed releases as drafts and publish only after the downloaded archive and checksums match Full CI and the extracted static and shared consumers pass. (#228)
- PRs limited to five prose guides now check documentation links and skip native jobs. The required `fixed-tlv-quality` result verifies every permitted skip. (#226)
- Split Linux coverage, source-package verification and fuzzing into independent PR and Full jobs. Memcheck uses the GCC Debug contract build, and Full retains the archive verified by the package job. (#225)
- Parallelized first-party formatting and static analysis on one CI runner and added per-tool and per-group timings while preserving C99 and C++17 source, header and test coverage. (#224)
- Split pull request and `main` CI into separate PR and Main workflows. PRs keep every existing check and the required `fixed-tlv-quality` result. Each push to `main` now builds, installs and relocates the merged commit's source archive, runs C99 and C++17 consumers against it, audits the workflows online and reports `main-quality`, without repeating the other PR checks. (#223)
- Moved manual, weekly and Release-triggered Full CI to a separate Full workflow that explicitly selects every Full-only check and records the commit, run, CMake presets and artifacts. Its gate checks every job and matrix leg, and Release attests and publishes only the archive from its own Full run. (#222)

### Added

- Added CMake presets for the Linux and Windows contract suites and Release package consumers, with the same profiles available locally and in CI. (#221)
- Documented [v0.3.0 compatibility and performance checks](docs/release-verification-v0.3.0.md), including results for v0.2.0 shared-library consumers and the measured cost of parsing Fixed TLV documents. (#212)
- Documented [Fixed TLV conformance and bounded BER interoperability](docs/format-conformance.md), including the native adapter's tested configurations and the limits of the BER comparison. (#211)
- Added a bounded definite-length BER profile for flat IO, measured structural IO and Document. Link `OpenTLV::ber` and select it through the C99 or C++17 Format API. (#210)
- Added C99 and C++17 Document operations for importing, editing, measuring and encoding trees with custom formats. Measurement and encoding use caller-provided workspace. The `OpenTLV::format_io` CMake target provides the compiled generic cursors used by Document. (#209)
- Added allocation-free C99 and C++17 cursors for reading and writing flat and nested elements with custom formats. (#208)
- Added an allocation-free C99 format API and C++17 policy adapter for decoding, measuring and encoding Fixed TLV elements. (#207)
- Documented the proposed v0.3.0 generic format contract, including a bounded definite-length BER profile and a compatibility plan for Fixed TLV callers. (#206)

## [0.2.0] - 2026-12-14

### Changed

- GCC and Clang now warn when an internal C caller ignores a required result in Core, IO or Document. The caller audit records the covered functions and intentional exclusions. (#166)
- Moved C++ event and classifier adaptation and optional IO diagnostic handling behind the internal wrapper boundary. Callers can use all 16 documented C/C++ conversion pairs through their existing public headers. (#171)
- **Breaking change.** All C and C++ names now follow the naming conventions: C names use the `opentlv_` and `OPENTLV_` roots, as in `opentlv_reader_next` and `OPENTLV_OK`, and C++ declarations move from `opentlv::core` and `opentlv::io` into `opentlv`. There are no compatibility aliases, so rebuild callers with the new names. (#159)

### Added

- Added runnable C99 and C++17 examples that navigate, edit and encode a Fixed TLV Document through the installed package. (#186)
- Exported `OpenTLV::document` in the build-tree and installed CMake packages for static and shared C99 and C++17 consumers. (#185)
- Added ordered edits and wire-backed subtree insertion and replacement to the C++17 Document API. Callers can measure and encode all roots or one subtree in a destination Fixed TLV format and retry a short buffer using the reported size. (#183)
- Added the move-only C++17 `opentlv::document` owner for creating and parsing trees. Its borrowed node handles support ordered traversal, duplicate-tag lookup and read-only access to node bytes and source locations. (#182)
- Specified the C++17 Document owner, node access and editing API, including which handles and views survive moves, edits and reparsing. (#181)
- Added `OPENTLV_STATIC_ASSERT(expr, msg)` for compile-time checks in headers shared by C99 and C++17 callers. (#167)
- Documented the compiler portability policy, including the approved macro inventory, fallback contracts and verified compiler coverage. (#165)
- Defined the C++17 ownership and construction contracts for borrowed cursors and owning handles, including copy, move, destruction and acquisition failure. (#161)
- Documented how C99 and C++17 callers handle results, request byte diagnostics and retry failed operations across Core, IO and Document. (#162)
- Defined the C ownership and lifecycle contracts for borrowed views, caller-owned initialization and library-owned creation and destruction, including copy and transfer semantics, failure cleanup and an audited API inventory. (#160)
- Added end-to-end verification for Document import, wire edits, source locations and encoding, with literal vectors, damaged input and an allocation failure at every point, plus import and location benchmarks. (#152)
- Documents can now be measured and encoded as Fixed TLV: `opentlv_document_measure` reports the size of a whole document or one node's subtree, and `opentlv_document_encode` writes it, also with another length field width or byte order. A failed encoding writes nothing, and a short buffer reports the required size. (#151)
- Documents can record where each imported node lay in its Fixed TLV input: set `OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS` in the new `flags` option and read a node's offset and size with `opentlv_document_source_location`. Without the flag, nodes use no extra storage. Set `flags` to zero in existing option initializers. (#150)
- Documents can atomically insert or replace a constructed node from its encoded Fixed TLV value and insert a selected element from its exact wire span. Each edit copies the full subtree before committing and increments the revision once. (#149)
- Documents can now be imported from Fixed TLV: `opentlv_document_parse` reads a complete buffer, and a builder takes structural events so roots can arrive in chunks. A failed import publishes nothing and releases every block it allocated. (#148)
- Defined the Document import contracts: `opentlv_document_parse` for a complete Fixed TLV buffer and a builder that takes structural events, so roots can arrive in chunks. A failed import never publishes a document. (#147)
- Added verification for Documents: random edits checked against an independent model with an allocation failure at every point, allocation checks, and benchmarks of time and storage per node. (#141)
- Documents can now be edited: insert nodes at the end or before a sibling, erase a node with its descendants, and replace a node in place. Each edit copies the bytes it needs, enforces the depth, length, node and size limits, and either succeeds or leaves the document unchanged, including when allocation fails. (#140)
- Documents can now be navigated and searched: walk roots, children, siblings and parents in insertion order, read each node's kind, tag and payload, and find direct children by tag, including duplicates. These reads never allocate or change the document. (#139)
- Added the `OpenTLV::document` library to the source build. It creates and destroys documents with the default or a caller's allocator, never falling back to another one, and reads their revision. (#138)
- Defined the Document contracts for an owned, editable tree of Fixed TLV nodes: the C99 functions, allocator and limits, node handles and revisions, and the new `OPENTLV_ERR_ALLOCATION` and `OPENTLV_ERR_LIMIT` results. (#137)
- Added verification for nested reading and writing: C and C++17 round trips with the flat cursors, Tree Reader and Tree Writer fuzz targets, allocation checks, and benchmarks of depth and workspace cost. (#131)
- Added the C++17 `tree_reader` and `tree_writer`, structural events and a `classifier` that calls a caller's policy object, through `<opentlv/tlv.hpp>` and the installed packages. Runnable C99 and C++17 examples write a nested element and read it back. (#130)
- Added the C99 Tree Writer to encode nested Fixed TLV into a caller-owned buffer. It uses one workspace frame per open container and rejects an event that would exceed a length or capacity limit before changing the output. (#129)
- Added the Tree Reader, which reads nested Fixed TLV as begin, element and end events using a caller-owned workspace, without allocating. It can skip the rest of an element. (#128)
- Defined the contracts for reading and writing nested Fixed TLV: tags classified by a caller policy through `opentlv_classifier_classify`, shared begin, element and end events, a caller-owned workspace that limits depth, and the new `OPENTLV_ERR_NESTING` and `OPENTLV_ERR_DEPTH` results. (#127)

## [0.1.0] - 2026-12-07

### Changed

- Promote `0.1.0-rc.1` to stable. (#107)

### Added

- Documented how to verify a release's signed tag in Git Bash on Windows and its provenance without the GitHub CLI, and how to keep the Actions allowlist in step with pinned release actions. (#107)

## [0.1.0-rc.1] - 2026-12-07

### Fixed

- The heap allocation check releases each allocator control block exactly once and reports allocation failures instead of leaking memory. (#117)

### Changed

- C++17 reads and checked value-view construction skip redundant descriptor initialization and preserve the caller's view on failure. (#69)
- Fixed TLV reads and writes select byte order once per length field, reducing measured instruction counts for complete records across all 16 layouts. (#68)
- Reduce repeated validation when measuring, reading and writing Fixed TLV elements, while preserving error precedence, diagnostics and transactional writes. (#67)
- Fixed TLV reads and writes skip diagnostic field preparation when diagnostics are omitted. C++17 callers also skip initializing and converting the diagnostic record. (#66)
- **Breaking change for C++ consumers.** The supported C++ standard has moved from C++11 to C++17. Set `CXX_STANDARD` to `17` on your CMake target to use `<opentlv/tlv.hpp>`. C consumers continue to use `<opentlv/tlv.h>` with C99. (#44)

### Added

- GitHub Releases include the source archive with `SHA256SUMS` and a build provenance attestation. The release guide explains how to verify a download against the signed tag. (#105)
- Added a release workflow that previews changelog notes and publishes prerelease or stable GitHub Releases with a signed tag after Full CI passes on the reviewed `main` commit. (#104)
- Added a Fixed TLV Core and IO source archive with checks that compare two clean builds, verify the packaged files and license, and test static and shared consumers from the extracted source. (#103)
- Added release checks that build the README consumer and C++17 guide examples against installed packages, compare program output with the README, and verify documentation links. (#102)
- Recorded the v0.1.0 Fixed TLV release baseline for public headers, Core and IO symbols, x86 and x64 layouts, and C99 and C++17 behavior. (#101)
- Added exact version lookup for the 0.1.0 CMake package and verified static and shared Core and IO consumers with `add_subdirectory`, `FetchContent` and `find_package`. Parent projects can opt into OpenTLV tests with `OPENTLV_BUILD_TESTS`. (#100)
- Added release package checks that build and run C99 and C++17 consumers at both the original and relocated install prefixes after removing the library source and build trees, and verify C-only production builds with FetchContent disconnected. (#99)
- Added offline regression tests for the contributor quality runner's commands, failure exit codes and performance revision checks. (#98)
- Added local commands for the Fixed TLV contract, formatting, static analysis and performance checks used in CI, and documented the Full CI evidence required for a release candidate. (#91)
- Added C and C++17 regression checks for short Fixed TLV appends past byte 255 across all 16 wire layouts, covering diagnostic offsets, cursor positions and destination bytes. (#90)
- Added Memcheck checks for Fixed TLV Core and IO, gave integration test reports readable wire-layout labels, and documented the C/C++ coverage gap in managed CodeQL. (#89)
- Added local and CI checks with clang-format, clang-tidy and Cppcheck for first-party C99 and C++17 sources, headers, examples and test tooling. (#88)
- Added Clang x64 Release and MSVC x64 Debug contract runs, with required ABI and native-size checks and compiler version reports across the x86 and x64 CI matrix. (#87)
- Added the `fixed-tlv-quality` CI check to report whether all jobs required for a pull request, push to `main`, or Full CI run passed. (#86)
- Added a reviewed Fixed TLV performance baseline and CI reports that flag instruction-count and binary-size increases and publish per-workload timing observations. (#80)
- Added opt-in checks for heap allocation during C99 and C++17 Fixed TLV calls and footprint reports for static and shared libraries and linked consumers. (#79)
- Added a Linux Callgrind probe that checks C99 and C++17 Fixed TLV workloads and compares each workload's instruction count across two runs. (#78)
- Added an opt-in Google Benchmark runner and JSON report checker for C99 and C++17 Fixed TLV field, sizing, reader and writer workloads. (#77)
- Added an opt-in Fixed TLV benchmark build with a shared C99 and C++17 workload catalog, golden fixture checks for all 16 layouts and per-configuration build metadata. (#76)
- Recorded the Core and IO public API and ABI baseline for v0.1.0 and added checks for module isolation, C signatures and layouts, and static and shared library symbols. (#65)
- Documented Fixed TLV ownership, aliasing and output guarantees for C99 and C++17, with regression tests for borrowed buffers, cursor copies and size boundaries. (#64)
- Documented the public C++17 API, buffer lifetimes and error handling, and added a Fixed TLV writer example checked alongside the reader against static and shared packages. (#51)
- Added C and C++17 equivalence checks for Fixed TLV lengths, cursor writes and round trips across all 16 wire layouts, including sanitizer and coverage runs. (#50)
- Added a build-tree CMake package so consumers can link `OpenTLV::core` and `OpenTLV::io` before installation. Both package locations propagate the C++17 requirement and support C99-only projects. (#49)
- Added C++17 result category and message lookups and conversions between C and C++ diagnostics that preserve the field, offset, and byte counts. (#48)
- Added C++17 one-shot and cursor writes for Fixed TLV with caller-owned output buffers and optional diagnostics. (#47)

- Added C++17 one-shot and cursor reads for Fixed TLV, with borrowed element views and optional diagnostics that identify incomplete fields. (#46)
- Added C++17 borrowed byte and element views, checked size conversions, and Fixed TLV length encoding, decoding, and measurement backed by the C99 Core. (#45)
- Documented how to run each contract suite and mapped the Fixed TLV behavioral scenarios to their CTest and compatibility checks. (#32)
- Added bounded libFuzzer tests for Fixed TLV read, write, and round-trip contracts, with seed replay and ASan/UBSan checks in CI. (#31)
- Added Win32 CI execution of the Core, IO, and integration suites with explicit checks for four-byte `size_t` and native-size boundary cases. (#30)
- Added CI coverage gates for reachable production lines, branches, and public API behavior across Core, IO, and integration tests. (#29)
- CI runs the Core, IO, and integration suites under ASan and UBSan, checks that each suite ran, and publishes CTest JUnit reports and logs. (#28)
- Added checks for test artifacts and test dependencies in relocated static and shared production packages consumed by C99 and C++11 projects. (#27)
- Added Fixed TLV integration tests with independent wire vectors, seeded binary round trips and truncated streams across all 16 length layouts. (#26)
- Added an IO GoogleTest suite for one-shot and cursor reads and writes. It checks borrowed views, diagnostic offsets and counts, and preservation of committed bytes when an append fails. (#25)
- Added GoogleTest coverage for the public Core API, including wire bytes for length fields of 1–8 bytes in both byte orders, borrowed values, size limits on 32-bit and 64-bit hosts, and result mappings. (#24)
- Added an opt-in Core smoke test discoverable through CTest. Test builds accept a checksum-verified GoogleTest archive for offline use. (#23)
- Added runnable C99 writer and C++11 reader examples for the installed OpenTLV package, with expected wire bytes and decoded output. (#12)
- Added workflow correctness and security checks for pull requests and `main`. Weekly and manual Full CI runs also compile the public headers with Clang and test installed static and shared packages with MSVC. (#11)
- Added sanitizer runs and reproducible line and branch coverage reports for the fixed TLV unit tests. (#10)
- Added a relocatable CMake package for static and shared builds. C99 and C++11 projects can link `OpenTLV::core` and `OpenTLV::io`. (#9)
- Added result categories and messages for Core and IO. Optional reader and writer diagnostics report byte offsets and required and available sizes for truncated input and short output buffers. (#8)
- Added a bounded fixed TLV writer for caller-provided buffers. A single write reports the required size on short output, and failed appends preserve the buffer and cursor. (#7)
- Added a bounded fixed TLV reader that returns borrowed elements, advances only after a complete element, and distinguishes end of input from truncation. (#6)
- Added borrowed tag, length, value, and element types, fixed-width length conversion in either byte order, and checked size calculations. (#5)
- Added the public `<opentlv/tlv.h>` header and documented the C99 and C++11 API conventions for the Fixed TLV Foundation. (#4)
- Documented how to contribute, report vulnerabilities privately, and merge changes under the repository's branch protections. (#1)

[Unreleased]: https://github.com/OpenTLV/opentlv/compare/v0.3.0...HEAD
[0.3.0]: https://github.com/OpenTLV/opentlv/compare/v0.3.0-rc.1...v0.3.0
[0.3.0-rc.1]: https://github.com/OpenTLV/opentlv/compare/v0.2.0...v0.3.0-rc.1
[0.2.0]: https://github.com/OpenTLV/opentlv/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/OpenTLV/opentlv/compare/v0.1.0-rc.1...v0.1.0
[0.1.0-rc.1]: https://github.com/OpenTLV/opentlv/releases/tag/v0.1.0-rc.1
