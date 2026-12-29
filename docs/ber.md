# Bounded definite-length BER

This page describes the released v0.3.0 implementation. For current headers, see [BER reading](ber-reading.md). The
[v0.4.0 contract proposal](ber-v0.4.md) defines its replacement.

Link `OpenTLV::ber` and initialize an `opentlv_format_t` with
`opentlv_format_init_ber(&format)` from `<opentlv/core/formats/ber.h>`.
In C++17, include `<opentlv/core/format.hpp>` and call
`opentlv::format::init_ber()`. There is one configuration. Each descriptor
refers to the library's immutable operation table and has no caller-owned
context. Copies can be used independently. A decoded tag, raw length and
value borrow the input. Document owns the identifier and payload it imports.

| Field | Accepted wire representation |
| --- | --- |
| Identifier | All four classes. Low numbers 0–30 use one octet. Numbers 31–16383 use high form with one or two minimal base-128 groups. Universal number zero is reserved. The raw tag includes class, constructed bit and all groups. |
| Length | The value count in octets. Counts 0–127 use one octet, 128–255 use `81` and one octet, and 256–65535 use `82` and two big-endian octets. |
| Content | Primitive content is opaque. Mask `0x20` in the first identifier octet marks constructed content. Its child encodings fill the declared interval exactly. Empty containers and concatenated roots are supported. |

This profile implements the [approved framing subset](generic-format-contract.md#selected-wire-scope).
Indefinite, reserved and nonminimal lengths, leading zero identifier groups
and wider fields are malformed. Semantic value typing, DER validation and
LDAP protocol validation are outside the profile.

## Reading and writing

The C99 example reads two adjacent roots, including private tag 128
(`DF 81 00 01 AA`), and copies their bytes through flat IO. The C++17
example traverses the LDAP Unbind envelope `30 05 02 01 01 42 00` and
relays both children through a measured Tree Writer. [C99 example](../examples/ber.c),
[C++17 example](../examples/ber.cpp).

Tree Reader validates a complete parent's own framing before publishing
BEGIN. Descending validates its children. Skip proceeds directly to END.
Tree Writer needs the encoded byte count of the children at BEGIN and one
caller-owned frame per open container. An unchanged subtree relayed between
BER descriptors can use the decoded value count because all accepted
encodings have minimal widths. After an edit or format change, measure the
children in the destination format. Document maintains the home-format
sizes across length transitions. [Structural IO](structural-io.md#generic-format-cursors),
[Document encoding](document-encode.md).

| Operation or input | Result |
| --- | --- |
| Empty element input | Format decode returns `END` and preserves the decoded output. The diagnostic has field `NONE` and no offset or counts. |
| `1F`, `1F 81` | The bounded descriptor reports a truncated tag at offset 0. Its required count is the minimum width needed to continue (2 or 3 octets respectively). The [standalone identifier reader](ber-v0.4.md#fields) omits the required count for an unterminated high tag. |
| `04 81` | Truncated length at offset 1. Two length octets are needed, one is available. |
| `04 81 7F` | Malformed length at offset 1. Malformed-field diagnostics record the available count and omit the required count. |
| `30 02 04 01` | Tree Reader publishes BEGIN, then reports nesting at offset 4. The child needs one value octet and has zero available. |
| Empty bare identifier | Invalid tag size. |
| Nonempty bare identifier with missing or extra octets | Classification returns malformed. |
| Measure a value of 65536 octets | Invalid length. |
| Request a structural kind conflicting with the identifier | Invalid argument. |
| BEGIN with unknown content size | Unsupported operation. The writer preserves its position, frames and output. |

## Validation

The [integration tests](../tests/integration/ber_test.cpp) check exact encodings,
both width transitions, size limits, diagnostics and ancestor growth. The
[bounded fuzz target](../tests/fuzz/ber.c) checks byte-identical flat and
structural re-encoding on accepted inputs.

The GCC 13.3 coverage run exercised all 74 executable lines and all 52 branch
outcomes in `src/core/ber.c`. The Clang AddressSanitizer and UndefinedBehaviorSanitizer
build passed all 485 CTest cases and the BER fuzz target completed its seed
replay and 30-second mutation run.

The [allocation probe](../benchmarks/allocation_probe.cpp) observed zero heap
allocations while initializing the profile, decoding, measuring and encoding
a 128-octet value with a three-octet identifier under both static and shared
linkage. The [Fixed TLV performance comparison](performance-baseline.md)
recorded zero increases across its 246 deterministic metrics with BER
packaged as a separate library.
