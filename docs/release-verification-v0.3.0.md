# v0.3.0 Generic Format Foundation verification

[Product acceptance for v0.3.0](https://github.com/OpenTLV/opentlv/issues/212)
records the 27/27 binary compatibility checks and approved performance results
for `899e88b36a8dfd9fdc505770baa27aae1583d3eb`. The stable release uses
the library sources, public headers and numeric CMake package version from
`0.3.0-rc.1`.

The published RC tag and source archive were independently verified against
`8d9de8b6d9405d2048a8f2276a05cd63f97ed0d2`, including the signed build
provenance. Static and shared installations from that archive each passed
seven C99 and eight C++17 consumer tests on Windows x64.
[RC verification](https://github.com/OpenTLV/opentlv/issues/251)

For stable publication, run Full CI and Release preview with `version=0.3.0`
and `publish=false` on the reviewed commit on protected `main`. Use that same
SHA for the production Release run after the checks below pass.

## Scope and compatibility

The [approved contract](generic-format-contract.md) covers Fixed TLV and
one bounded definite-length BER profile. The [format epic](https://github.com/OpenTLV/opentlv/issues/205)
records the merges for Core (#207), flat and structural IO (#208),
Document (#209), BER (#210) and interoperability (#211). All five dependencies are closed.

| Contract | Implementation and evidence |
| --- | --- |
| Fixed TLV wire behavior | Raw identifier bytes retain their width and leading zeroes. Lengths use 1–8 octets in either byte order. Independent vectors and C99/C++17 round trips cover all 16 length layouts, including truncation and short-output behavior. [Fixed TLV](fixed-tlv.md) · [Wire tests](../tests/integration/fixed_round_trip_test.cpp) |
| Generic Core and IO | Descriptors validate decoded extents and measured sizes. Flat and structural cursors borrow storage. Structural writers use caller-owned frames and accept measured BEGIN for either profile. Fixed TLV also supports unknown-size BEGIN. [Core](format-core.md) · [Structural IO](structural-io.md#generic-format-cursors) |
| Document | Import and edits own their data. A failed edit preserves the tree and revision. Read-only navigation, measurement and encoding make zero allocator requests. Alternate-format encoding uses caller-owned scratch sized for the selected nodes. [Document tests](../tests/document/format_test.cpp) · [Encoding contract](document-encode.md) |
| Bounded BER | Identifiers support tag numbers through 16383 and definite lengths through 65535 octets. Constructed values require measured BEGIN. Values remain opaque. Indefinite lengths, general ASN.1 typing, CER/DER and LDAP validation are outside scope, as are Query, Codec, Schema, Generator and language bindings. [BER profile and boundary tests](ber.md) |

Fixed callers can keep their existing initializers, headers and entry points.
To adopt the generic API, initialize a Fixed or BER descriptor and use the
generic cursor, options and frame types. Size Document scratch for the
destination. Link `OpenTLV::format_io` for compiled cursors and
`OpenTLV::ber` for BER. Shared deployments using Document also need the
compiled format IO library. The v0.2.0 header, signature and layout
inventory is unchanged at the inspected revision. The static/shared export
audit covers 17 Core, 18 IO, 36 Document, 10 compiled format IO and one BER
symbol. Both local Windows DLL audits matched those counts.
[API and ABI](api-abi.md) · [Export checker](../tests/check_symbols.py)

## Released binaries against the implementation

The v0.2.0 [package consumer project](https://github.com/OpenTLV/opentlv/tree/63cde84f5b7f7f45785e29eff58e30c5bb7caf4c/tests/package)
was built with that release's installed headers and shared libraries.
Each executable ran once against the released libraries as a control, then
again against the inspected commit's installed libraries without recompiling
or relinking. The four consumer cases exercise Core, flat IO, tree IO and
Document. The C++ suite also checks the ABI layout.

| Local Release build | Released control, C99 / C++17 | Candidate libraries, C99 / C++17 |
| --- | --- | --- |
| GCC 15.2, Linux x86-64 | 4/4 · 5/5 | 4/4 · 5/5 |
| MSVC 19.52, Win32 | 4/4 · 5/5 | 4/4 · 5/5 |
| MSVC 19.52, Windows x64 | 4/4 · 5/5 | 4/4 · 5/5 |

To repeat on the final candidate, use separate source trees at v0.2.0
(`63cde84f5b7f7f45785e29eff58e30c5bb7caf4c`) and at the candidate SHA.
Repeat these steps for each target architecture.

1. Configure each library with `BUILD_SHARED_LIBS=ON`, build Release and install into separate prefixes.
2. Configure **the released** `tests/package` twice, passing
   `-DCONSUMER_LANGUAGE=C` or `CXX`, `-DEXPECTED_LIBRARY_TYPE=SHARED_LIBRARY`
   and `-DPACKAGE_PREFIX=<absolute released prefix>`. Build each in Release.
3. Run `ctest --test-dir <consumer-build> -C Release --no-tests=error --output-on-failure`
   in each build against the released runtime. Repeat with the same executables
   and the candidate runtime. On Linux, move the released install aside, set
   `LD_LIBRARY_PATH` to the candidate library directory and check with `ldd`
   that each consumer's OpenTLV dependencies resolve there. On Windows, keep
   consumer directories free of DLLs and run CTest by absolute path with
   only the selected install's `bin` and Windows system directories on `PATH`.
   Check for nine individual passes per architecture, including `abi-layout`.

## Performance and interoperability

The [push Callgrind comparison](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/job/153289284040)
against `5762912144f047c58e8e838b0e44a2d75aaf6e2f` reported zero increases
across 56 instruction counts and 190 footprint metrics. It also collected
3,584 wall-time medians. The [Core performance review](format-performance.md)
records the approved baseline change and its static/shared footprint cost.

The [paired Document report](../benchmarks/evidence/document-v0.3.0-linux-x86_64.json)
compares the inspected commit against `f6f761bb992ea5e3b307be778de66b046fd50278`.
The existing harness ran on Linux x86-64 with GCC 15.2 and Valgrind 3.26.
Both instruction runs agreed for each revision. Nine of 13 profiles grew.
All three structural IO profiles and whole-document `encode/chain4` kept
their counts. All 72 Document workloads kept their allocation request counts.

| Document metric | Baseline | Inspected commit |
| --- | ---: | ---: |
| Parse 64 flat roots, instructions | 37,008 | 40,187 (+8.6%) |
| Parse 64 flat roots, peak requested bytes | 4,560 | 5,608 (+23.0%) |
| Parse 64 flat roots, allocation requests | 65 | 65 |
| Encode a four-container chain, instructions / new allocations | 3,087 / 0 | 3,087 / 0 |
| Static library footprint, bytes | 25,660 | 52,038 |
| Shared library footprint, bytes | 30,280 | 64,880 |

Footprint counts the Document library and, on the inspected commit, its
compiled format IO dependency. The JSON includes every section delta and
102 timing medians. To reproduce it, use the inspected commit's
`benchmarks/measure_document.py` with clean checkouts of the baseline and
inspected commit. [Paired measurement procedure](document-performance.md#reproduce-the-comparison)

The [workspace measurement](document-performance.md#generic-document-measurements)
for a two-deep generic example uses two 40-byte writer frames on this ABI,
plus two 16-byte accumulators and two 8-byte saved sizes for alternate-format
encoding. The maintainer conditionally accepted the measured `parse/flat64`
cost for v0.3.0 in exchange for the shared Format model and bounded BER
support. On the final protected-main candidate, confirm the instruction and
peak requested storage deltas, all 65 allocation requests, the 246 protected
Fixed metrics and the existing allocation and compatibility guarantees.
A material increase or a contract violation requires renewed review. Final
approval also requires passing Full CI and Release preview on that same SHA.
[Maintainer decision](https://github.com/OpenTLV/opentlv/issues/212#issuecomment-8160225575)

The [independent comparison](format-conformance.md) tested `4199cd2d13070e3ee3ce630dca1765c8b76bcd26`.
Only documentation and evidence changed between that commit and the inspected
revision. Probe judged **282/282** eligible Fixed sequence-reader cases
(268 acceptances and 14 rejections). OpenSSL agreed on **10/10** comparable
bounded BER inputs, with one flat/structural operation mismatch excluded.
The generic Fixed cursor awaits [TestLab #43](https://github.com/OpenTLV/opentlv-testlab/issues/43).
BER had **zero eligible Probe checks**, tracked in [Corpus #40](https://github.com/OpenTLV/opentlv-corpus/issues/40).
The scope decision in [#211](https://github.com/OpenTLV/opentlv/issues/211) defers both adapter gaps.

## Hosted evidence and release blockers

The [Fixed TLV push](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/attempts/1)
passed on the inspected commit. Nine jobs succeeded, including first-party
analysis and the [aggregate quality gate](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/job/153299168594).
The Windows package matrix was skipped as expected for a push.
[Managed CodeQL](https://github.com/OpenTLV/opentlv/actions/runs/49759110982)
passed its C/C++, Actions and Python jobs. No manual or scheduled Full run
or Release preview was present on this SHA at verification time.

| Push evidence | Run artifacts |
| --- | --- |
| Linux GCC Debug/Release, Clang Release and Clang ASan/UBSan each passed 485/485 cases. Reproducible coverage, source archive and static/shared C99/C++17 package checks passed. | [CTest reports](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16979158913) · [Coverage reports](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16979224152) |
| All six fuzz targets completed seed replay and mutation. Memcheck found zero errors across 116 Core, 104 IO, 139 Document and 123 integration cases. | [Linux job log](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/job/153289284004) · [Memcheck reports](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16981800109) |
| MSVC Win32 Release 489/489 and x64 Debug 485/485 | [Win32 CTest](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16979549719) · [x64 CTest](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16980366173) |
| Allocation checks and two clean footprint builds per linkage | [Static resources](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16979699989) · [Shared resources](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16979023056) |
| Pinned Fixed instruction and size budgets | [Callgrind profiles](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16980231705) · [Performance comparison](https://github.com/OpenTLV/opentlv/actions/runs/49759113252/artifacts/16978713532) |

1. Review a versioned candidate on protected `main` with matching CMake/package version,
   dated changelog, exact-version consumer examples and release artifact guide.
   Use the [verified CI matrix and remaining production checks](ci-workflow-audit.md#release-handoff)
   if the candidate uses the revised CI workflow. Otherwise, follow the existing approved workflow.
2. Verify that Full CI and the [Release preview](governance.md#preview-a-candidate)
   both pass on that SHA. Record the attempt, job and artifact IDs, including
   the Full-only Clang header check, repeated native contracts, both Windows
   package architectures, paired Document comparison and versioned source
   archive. Verify its checksum and embedded commit. Retain the same-SHA
   sanitizer, fuzz, Memcheck, resource and CodeQL results and repeat the
   released-binary check above. Resolve failures and obtain explicit review
   for measured regressions or changes to a baseline. [Full CI evidence](quality.md#full-ci-and-release-evidence)
3. After acceptance in [#212](https://github.com/OpenTLV/opentlv/issues/212),
   publication uses the existing Release workflow on the approved SHA.
   Verify its signed tag target, release notes, downloaded archive,
   checksums and provenance under the [release procedure](release-artifacts.md).
