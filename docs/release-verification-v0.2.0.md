# v0.2.0 Document release verification

[Issue #203](https://github.com/OpenTLV/opentlv/issues/203) tracks preparation of the
versioned candidate. Independent verification in [issue #197](https://github.com/OpenTLV/opentlv/issues/197)
uses the resulting protected `main` SHA.

## Pre-versioning checks on 2026-12-14

Candidate preparation failed when protected
`main` pointed to [`121a5aa2436190d2a995eb78dcc521f496f6961d`](https://github.com/OpenTLV/opentlv/commit/121a5aa2436190d2a995eb78dcc521f496f6961d).
Its CMake project declared `0.1.0`, its Document changes were under
`Unreleased`, and its first dated changelog section was `0.1.0`.
The release artifact guide described the v0.1.0 Core and IO distribution.
No `v0.2.0*` tag was present on the remote.

## Candidate and baselines

| Local check on the reviewed SHA | Result |
| --- | --- |
| Candidate preparation | `scripts/prepare_release.py --version 0.2.0` rejected the candidate with `expected a release version with CMake version 0.1.0, got '0.2.0'`. |
| Changelog extraction | The release workflow's extractor at `db813248c730dd29b217ad90d6a85a562ed98cd6` independently reported `first changelog release is '0.1.0', expected '0.2.0'`. |
| Released ABI reference | The remote `v0.1.0` tag object `456f87ed5e3137f58938ec03f120adf73ea46d40` resolves to `c7edfc7e49011e0088ee9693509997d18b3a7568`. `git verify-tag --raw` succeeded with fingerprint `49D8C15C82037347080054D15354E92EB8287A98` from the repository signing key. |
| Performance references | Flat comparator pin `3c5a4b11ecca09e18f2099997a2f887ab4f1cb41`. Document comparator pin `f6f761bb992ea5e3b307be778de66b046fd50278`. Both pins and the released ABI commit are ancestors of the reviewed SHA. The Document pin comes from the workflow. A Full run must confirm it in `document-comparison/comparison.json`. |
| Source reproduction | Two clean local checkouts with different `core.autocrlf` settings produced identical `opentlv-0.1.0-source.tar.gz` bytes at the reviewed SHA. The archive inventory, Git blob contents, modes, timestamps and embedded commit matched. `release_assets.py verify` accepted the archive (SHA-256 `4e7ae5c82126236fd494a62afff3a135c7b7e116410651814a4c41ad36690637`) and `SHA256SUMS` (`0b8700879ae862065523936ed6ab01a57eaaa9c2a98026bc8dae61cd07262441`). Local toolchain: Git 2.56.1.windows.2, Python 3.15.2, zlib 1.3.1.zlib-ng. |
| Documentation and gate checks | The pinned organization link checker validated 492 targets in 27 Markdown files on the reviewed commit. Both local `test_release_quality.py` tests passed, including the negative controls for missing or skipped allocator and consumer results. |

GitHub reported the four foundation epics (#122–#125) and the four preceding
quality tasks (#193–#196) closed. Their parent quality epic still has final
verification open. The [Document coverage inventory](document-quality-v0.2.0.md)
identifies the tests for malformed inputs, rollback and allocator failures.
[Quality epic #126](https://github.com/OpenTLV/opentlv/issues/126)

## Hosted evidence on the reviewed SHA

GitHub listed two runs on this SHA. Neither was a Full CI dispatch, schedule
or Release preview. The [Fixed TLV push, attempt 1](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/attempts/1)
ran the GCC and Clang contracts, ASan/UBSan, coverage and Linux source
reproducibility and static/shared consumer checks. Those steps passed using
the version declared by this commit. All ten Linux static/shared consumer
runs reported `abi-layout` passed. Five fuzz targets completed their mutation
runs and the Memcheck step passed.

The Linux job reported SHA-256 `7a67e74c67da0c947bf96bc3a15b9ec45bb1269cad38b22d1385c98ccee37542`
for `opentlv-0.1.0-source.tar.gz` and
`d7f615d871ee2d508c877637347c8434a63df33a86a8b04a1d32fb016bfe1204` for
`SHA256SUMS`. The Windows and Linux builds each reproduced their own bytes.
Their compressed digests differ. The push skipped the source upload, so a
cross-host comparison of the uncompressed tar streams was unavailable.

The [managed CodeQL run, attempt 1](https://github.com/OpenTLV/opentlv/actions/runs/49235116924/attempts/1)
passed for [C/C++](https://github.com/OpenTLV/opentlv/actions/runs/49235116924/job/151468021560),
[Actions](https://github.com/OpenTLV/opentlv/actions/runs/49235116924/job/151468021246)
and [Python](https://github.com/OpenTLV/opentlv/actions/runs/49235116924/job/151468021585).
The C/C++ log reported build mode `none` and 98/98 C++ files and 59/59 C
files scanned. Public requests for the CodeQL setup and analyses returned HTTP 401.
The query suite, per-path extraction coverage and disposition
of alerts still need verification on the final candidate.

Both Windows contract logs recorded passes for `abi-layout` and
`DocumentModel.MatchesRandomEditsWithAnAllocationFailureAtEveryRequest`.
The Callgrind log reported a passing flat performance comparison.

The push concluded successfully. Nine jobs passed and the Windows package matrix was skipped.

| Fixed TLV push job | Result |
| --- | --- |
| [fixed-tlv](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019491) | success |
| [first-party-analysis](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019762) | success |
| [workflow-analyzers](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019764) | success |
| [resource-usage (shared)](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019860) | success |
| [resource-usage (static)](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019892) | success |
| [windows-x86](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019904) | success |
| [callgrind](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019954) | success |
| [windows-x64](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468019991) | success |
| [windows-package](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151468021529) | skipped |
| [fixed-tlv-quality](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/job/151473506061) | success |

GitHub reported the following push artifacts and ZIP SHA-256 digests.
These values are Actions metadata. Independent download verification of
the release artifacts awaits a versioned Full run.

| Artifact | ID | GitHub ZIP SHA-256 |
| --- | --- | --- |
| `callgrind-instruction-counts` | [16726803499](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16726803499) | `7adc590bcb8e76a051b245d090a829c42677b5ddfc5c0cd8441eb93233d76667` |
| `coverage-reports` | [16727132354](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16727132354) | `4be4c4d77259714340ae3e5615c23ce5c254ebb2d1118019b998360037343873` |
| `ctest-reports` | [16726452357](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16726452357) | `fb50ca751d04aa03aac52193a068dc0414f2448a150f921247d50cf32baa933b` |
| `ctest-reports-x64` | [16725949246](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16725949246) | `ebf4402fd081131e79850b5de873e651d3a4bfe860545d81357be729d431abdb` |
| `ctest-reports-x86` | [16727355302](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16727355302) | `8fc65a4c0a06ba9b3e34e9a022674720d0137e03dcbf7500222f5a308f5268a7` |
| `fixed-tlv-memcheck` | [16727481579](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16727481579) | `8ccc596a40ae257a4d62501dd60ba45e109da0c99b6c8d5efde6ea08d0713551` |
| `fixed-tlv-performance` | [16726702809](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16726702809) | `de9fc03f4e265d19425af78dad1be2bf90d3d1b333f16a2758126c5f00ca9206` |
| `fixed-tlv-resource-usage-shared` | [16726469692](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16726469692) | `b293c8d478d08d28726e683fe4d7eaffa8932dd09c1fda3b508be46ab6ea06e0` |
| `fixed-tlv-resource-usage-static` | [16726338328](https://github.com/OpenTLV/opentlv/actions/runs/49235118370/artifacts/16726338328) | `f1a8dde04b76ec1e39b38e52dae0cc2572992adaf717d29a6a8473741a19ac52` |

## Evidence required for sign-off

1. Merge the reviewed release version, dated changelog and matching
   distribution documentation on protected `main`. Record the resulting
   SHA and run the [Release preview](governance.md#preview-a-candidate)
   with that SHA, the exact version and publication disabled.
2. On that run, verify the Full-only Clang header check, repeated GCC and
   MSVC inventories, and static/shared package consumers on Linux x64 and
   MSVC Win32/x64. Record the passing `abi-layout` entries for each
   supported profile and consumer mode, relocated package results and the
   11 Core, 18 IO and 25 Document exports. Preserve the malformed-input,
   allocation-failure, fuzz, sanitizer, coverage and Memcheck results.
3. Check both performance comparisons, including the actual baseline and
   candidate SHAs, allocator counters, instruction counts and static/shared
   footprint. Review CodeQL coverage and findings for the same SHA.
4. Retain the Full run's artifacts, IDs and ZIP digests. Independently
   hash the downloaded ZIPs and verify the source archive, `SHA256SUMS`,
   embedded commit, version and reproducibility with the [existing release
   checks](release-artifacts.md#verify-the-archive). Tag signing and
   attestation belong to the publication workflow after sign-off.

The [Full CI procedure](quality.md#full-ci-and-release-evidence) defines the
required evidence. The push omitted the Full-only comparisons, Windows
package jobs and source archive upload. Its artifacts cannot establish the
v0.2.0 archive digest or close verification.
