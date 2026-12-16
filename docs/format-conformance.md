# Format conformance and interoperability

At OpenTLV revision `4199cd2d13070e3ee3ce630dca1765c8b76bcd26`, Probe
judged all **282 of 282** eligible Fixed TLV checks as passes. For bounded
definite-length BER, OpenTLV and OpenSSL agreed on the framing or rejection
of **10 of 10** comparable inputs. The two counts measure different operations.
[Fixed Probe report](evidence/fixed-probe.json) · [Approved wire profiles](generic-format-contract.md#selected-wire-scope)

| Profile and operation | Evidence at this revision |
| --- | --- |
| Fixed edition 1, flat strict sequence decode | One native TestLab adapter calls the public Fixed reader. Probe compares its completed observations with independently specified Corpus expectations. |
| Fixed generic descriptor, encode, structural IO and Document | The native adapter exposes only the Fixed reader. The generic descriptor has separate [Core tests](../tests/core/format_test.cpp). The Corpus pass count applies only to the adapter's entry point. |
| Bounded BER, decode element headers and traverse definite children | OpenSSL supplies a second implementation for the literal wire inputs below. The common observations are identifier class and number, primitive/constructed bit, extents, child offsets or rejection, as applicable. |
| Bounded BER, profile-specific rejection, encoding and Document edits | [OpenTLV integration tests](../tests/integration/ber_test.cpp) check exact bytes, diagnostics and edit results. OpenSSL can read the encoded bytes. Its parser has different rules for permissible encodings and exposes no comparable Document editing operation. |

## Fixed TLV

Probe sends an opaque request ID, the standard and rules, configuration,
input octets and requested operation. The native process receives no case
ID, expected elements, rejection reason or verdict. Probe keeps the case
expectation in the evaluator. For an acceptance it compares the complete
ordered element list. For a rejection it compares the outcome and reports
the reason match separately. A malformed protocol record or an adapter
failure is an execution error. An unsupported capability or native limit
cannot produce a judged pass. [Protocol][protocol] · [Evaluation contract][evaluation]

Core returns the identifier octets in wire order. The adapter emits two
lowercase hexadecimal digits per identifier octet, traversing them in wire
order for a big-endian tag and in reverse order for a little-endian tag.
It preserves leading zeroes and copies the value verbatim. Length-field
order controls only the value count. The adapter publishes a sequence
after reaching the end of the input, so a truncated suffix rejects the
whole sequence. [Adapter implementation][adapter] · [Fixed edition 1][fixed]

| Active checks | Evidence |
| --- | --- |
| 1–18 | Empty, repeated and zero tags, empty values, independent field orders and truncation. For example, cases 8 and 9 observe tag `1234` from wire tags `3412` (LE) and `1234` (BE). |
| 19–274 | One complete element for each of 256/256 tag-width, length-width and byte-order combinations (225 distinct wire interpretations). Case 253 maps `debc9a7856341200` to `00123456789abcde` and returns the six value octets `0000ff0200ff`. |
| 275–282 | Eight-octet tags at zero, both sides of the signed boundary and the unsigned maximum. Incomplete suffixes and short inputs declaring lengths up to 2⁶⁴ − 1 exercise rejection without large buffers. |

The 268 acceptances and 14 rejections all matched. The adapter identified
the exact truncated field for all 14 (3 tags, 3 lengths, 8 values).
Probe reported 282 selected, attempted and judged, zero failures, unsupported
checks, inapplicable checks or errors, and exit 0. The handshake declared
`native-input-size` on this 64-bit target. No check hit an implementation
limit. Identifier widths above eight octets fall outside the Corpus edition.
Coverage of all configuration spellings applies to valid inputs. Malformed
and boundary inputs occur in selected configurations. [Corpus coverage audit][audit]

### Reproduce the Fixed report

| Input | Version or revision |
| --- | --- |
| OpenTLV | CMake project version `0.2.0`, candidate commit `4199cd2d13070e3ee3ce630dca1765c8b76bcd26` |
| TestLab native adapter | `0.1.0-dev`, source export at `7d81f7a3e700cd1451f3f4f056a437997f900d57` |
| Probe | `0.1.0.dev0`, `ee3fd56f1171e0c22b52b162f5ad7b9c5622e2fb`, protocol 1 and report schema 1 |
| Corpus | `9979244b61c6ee5d2e6c5c00ad4c82c651b00d6d`, default active conformance collection |
| Build and evaluator | Linux x86-64, GCC/G++ 15.2.0, CMake 4.2.3, Python 3.14.4, jsonschema 4.26.0 |

Use the [TestLab dependency setup][setup] to install the pinned Probe
environment. In a POSIX shell, set `CORE`, `LAB`, `PROBE` and `CORPUS`
to absolute checkout paths. Check out Probe and Corpus at the table's
revisions. Work in a fresh TestLab source export. Its build generates the
implementation identity from the candidate pins and omits the optional
adapter revision when the source has no Git metadata.

```sh
set -eu
candidate=4199cd2d13070e3ee3ce630dca1765c8b76bcd26
work=$(mktemp -d)
cd "$work"
git -C "$LAB" archive 7d81f7a3e700cd1451f3f4f056a437997f900d57 | tar -xf -
mkdir -p build/deps
git clone --no-checkout "$CORPUS" build/deps/opentlv-corpus
git -C build/deps/opentlv-corpus switch --detach 9979244b61c6ee5d2e6c5c00ad4c82c651b00d6d
python "$CORE/scripts/package_source.py" --ref "$candidate" --output-dir "$work/build"
echo '21776dd202d0c964db803e94aab5dfcc671f12ec3882306a6f78b9907e7d24a1  build/opentlv-0.2.0-source.tar.gz' | sha256sum -c -
python - <<'PY'
import json
from pathlib import Path
p = Path("pins.json")
pins = json.loads(p.read_bytes())
pins["corpus"]["commit"] = "9979244b61c6ee5d2e6c5c00ad4c82c651b00d6d"
p.write_text(json.dumps(pins, indent=2) + "\n")
PY
pkg=$(python -I -c 'from pathlib import Path; import opentlv_probe; print(Path(opentlv_probe.__file__).parent)')
cmake -D PROBE_DIR="$PROBE" -D PROBE_PACKAGE_DIR="$pkg" -D CORPUS_DIR=build/deps/opentlv-corpus -P cmake/check-pins.cmake
```

In that export, point TestLab at the candidate archive. This local build
input gives the handshake the tested commit even though the library's
version string still matches the published release.

```sh
python - "$candidate" <<'PY'
import hashlib, json, sys
from pathlib import Path
p = Path("pins.json")
pins = json.loads(p.read_bytes())
archive = Path("build/opentlv-0.2.0-source.tar.gz").resolve()
pins["opentlv"] = {"version": "0.2.0", "commit": sys.argv[1],
                  "archive": {"url": archive.as_uri(), "sha256": hashlib.sha256(archive.read_bytes()).hexdigest()}}
p.write_text(json.dumps(pins, indent=2) + "\n")
PY
cmake -S . -B build/adapter -DCMAKE_BUILD_TYPE=Release
cmake --build build/adapter
python tests/adapter.py build/adapter/opentlv-adapter "$PROBE/src/opentlv_probe/protocol"
opentlv-probe run --corpus build/deps/opentlv-corpus --report build/fixed-report.json -- build/adapter/opentlv-adapter
opentlv-probe select --corpus build/deps/opentlv-corpus > build/fixed-selection.tsv
```

The adapter transcript checks passed. The saved report validated against
Probe's pinned schema. Its ordered check IDs, definition digests and states
matched the selection, and its registry and lifecycle hashes matched the
Corpus files. Follow [TestLab's report verification][verify] with the pinned
Probe checkout. The report includes the absolute Corpus root, so a new
checkout can change the file hash. To compare the machine-independent part
of a repeat run, compare `implementations[0].checks` with that array in the
[retained report](evidence/fixed-probe.json). The original report SHA-256
is `cbfc82dfb495843c4b248d8bed5e664ba1c9e8307ced0a2ce7447de2cd3c6cee`.
The case expectations in the report are from the [MIT-licensed Corpus][license].

## Bounded definite-length BER

The expected headers and rejection conditions below follow the
[approved BER profile](ber.md). The [C99 example](../examples/ber.c),
[C++17 example](../examples/ber.cpp) and four [BER integration tests](../tests/integration/ber_test.cpp)
passed with MSVC 19.52 on Windows x64. OpenSSL 4.1.0 (Cygwin x86-64)
read the same wire literals. Five complete inputs matched the listed
framing, and five incomplete inputs produced a parse error in both
implementations. Error text and numeric diagnostic codes are specific to
each implementation.

| Input hex (`× N` repeats the preceding octet) | Common observation |
| --- | --- |
| `4200 df810001aa` | Two primitive roots. Application 2 at offset 0 has length 0. Private 128 at offset 2 has length 1. |
| `3005 020101 4200` | A constructed SEQUENCE of length 5 contains an INTEGER at offset 2 and empty application 2 at offset 5. |
| `9f7f81ff` + `aa × 255` | Context-specific primitive 127, four header octets and 255 value octets. |
| `df8100820100` + `aa × 256` | Private primitive 128, six header octets and 256 value octets. |
| `308180047e` + `bb × 126` | The edited SEQUENCE has length 128. Its child starts at offset 3 and contains 126 octets. |
| `1f81` | Incomplete high-form identifier. |
| `0481`, `048201` (two inputs) | Each long-form length is missing its final octet. |
| `0482ffff` | The length declares 65535 octets and the value is absent. |
| `300204014200` | The parent at offset 0 is complete. Descending finds a child whose value crosses the parent end at offset 4. |

To repeat, run `ctest -R '^Ber\.' --output-on-failure` in the
[test build](testing.md#build-and-run) and the two `ber` tests in the
[examples build](../examples/CMakeLists.txt). Pass each table input as
binary to OpenSSL. For example, this reproduces the 255/256 transition's
upper endpoint and prints the tag class, number, header width and length.

```sh
python -c 'import sys; sys.stdout.buffer.write(bytes.fromhex("df8100820100") + b"\xaa" * 256)' | openssl asn1parse -inform DER
```

One additional input, `ffff7f82ffff` followed by 65535 `aa` octets,
demonstrates the comparison boundary. OpenTLV flat decode accepts the outer
constructed element. OpenSSL reports the same private tag 16383, six-octet
header and length 65535, then rejects while descending. The different
operations exclude this input from both the agreement and mismatch counts.

### Remaining integration work

The pinned Corpus registers only Fixed edition 1, and the TestLab handshake
advertises only its flat decode request. BER therefore has **zero eligible
Probe checks**. A BER Corpus run needs an edition, payload schema and
reviewed expectations owned by Corpus, plus a matching support declaration
and observation mapping in TestLab. The cases above specify a starting
selection. A strict flat sequence should keep raw identifiers and opaque
values. Child-boundary checks require a traversal request. Probe's protocol
already carries the operation and view. Fixed generic cursor coverage through
Probe likewise requires TestLab to exercise that entry point. These gaps
remain open for review under [#211](https://github.com/OpenTLV/opentlv/issues/211).

[adapter]: https://github.com/OpenTLV/opentlv-testlab/blob/7d81f7a3e700cd1451f3f4f056a437997f900d57/src/main.cpp
[setup]: https://github.com/OpenTLV/opentlv-testlab/blob/7d81f7a3e700cd1451f3f4f056a437997f900d57/docs/dependencies.md
[verify]: https://github.com/OpenTLV/opentlv-testlab/blob/7d81f7a3e700cd1451f3f4f056a437997f900d57/docs/fixed-execution.md#verify-the-report
[fixed]: https://github.com/OpenTLV/opentlv-corpus/blob/9979244b61c6ee5d2e6c5c00ad4c82c651b00d6d/fixed/README.md
[audit]: https://github.com/OpenTLV/opentlv-corpus/blob/3cc5d4813e7b694b8182cb564b65a90e5ebfcb3b/docs/fixed-coverage.md
[license]: https://github.com/OpenTLV/opentlv-corpus/blob/9979244b61c6ee5d2e6c5c00ad4c82c651b00d6d/LICENSE
[protocol]: https://github.com/OpenTLV/opentlv-probe/blob/ee3fd56f1171e0c22b52b162f5ad7b9c5622e2fb/docs/adapter-protocol.md
[evaluation]: https://github.com/OpenTLV/opentlv-probe/blob/ee3fd56f1171e0c22b52b162f5ad7b9c5622e2fb/docs/report.md
