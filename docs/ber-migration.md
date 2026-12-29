# Migrating BER callers to v0.4.0

This checklist covers the [v0.4.0 contract](ber-v0.4.md). The single
v0.4.0 BER descriptor replaces the v0.3.0 bounded profile, its initializer
signature and its round-trip guarantees. There is no bounded preset or
compatibility alias. Link `OpenTLV::ber` and the IO or Document target you
use. The [v0.3.0 reference](ber.md) applies to released headers and binaries.

## Rebuild and initialize

Rebuild C99 and C++17 consumers, custom Format providers and shared-library
dependents against one matching v0.4.0 package. The descriptor owns limits,
the operation table gains framing operations, and generic framing, events,
frames and cursors gain state. Reusing an old shared object or an array
sized from an old header can pass storage of the wrong size even when a
symbol name matches. Use package version selection and the target's
transitive dependencies for both static and shared builds.

Replace `opentlv_format_init_ber(&format)` with explicit settings. This
C99 example accepts raw identifiers up to 24 octets, caps each
value at one MiB and retains the default nesting limit.

```c
opentlv_format_t format;
opentlv_ber_limits_t limits = opentlv_ber_default_limits();
limits.max_tag_octets = 24;
limits.max_value_octets = 1048576;
opentlv_result_t status = opentlv_format_init_ber(&format, &limits);
```

In C++17, include `<opentlv/core/formats/ber.hpp>` and replace
`format.init_ber()` with `opentlv::ber::init(format)` for the defaults.
Call `opentlv::ber::init(format, limits)` to specify resource budgets. The
standalone field API can read a tag without reading a length or a value.
The byte array must outlive the borrowed identifier.

```cpp
#include <opentlv/core/format.hpp>
#include <opentlv/core/formats/ber.hpp>

opentlv::result read_tag_number(std::uint64_t& number)
{
    const auto limits = opentlv::ber::default_limits();
    const std::uint8_t bytes[] = {0x9f, 0x81, 0x00};
    opentlv::ber::identifier id{};
    const auto status = opentlv::ber::identifier_read(limits, {bytes, sizeof bytes}, id);
    if (status != opentlv::result::ok)
        return status;
    return opentlv::ber::identifier_number(limits, id.raw, number); // 128
}
```

## Update call sites and tests

| Caller | Required change |
| --- | --- |
| Field decoder | Remove three-octet tag and two-count-octet length buffers. Numeric identifier construction needs up to 11 octets. Use the raw span or its measured width when relaying arbitrary tags. A long length field may consume 127 octets even for value zero. Apply application budgets explicitly. |
| Flat reader | Supply scan workspace for an indefinite element. Advance by its complete extent. Preserve the observed raw length and trailer ranges when the original encoding matters. Use a structural reader for validation of every descendant. |
| Tree Reader / builder | Consume tag and form on BEGIN, primitive payload on ELEMENT and completed source ranges on END. For fragmented input keep the prefix and continuation alive. Treat missing EOC as incomplete input or as a hard-boundary nesting failure. |
| Flat or Tree Writer | Run checked preflight for already encoded children. A known child-byte count refers to the destination encoding. Choose indefinite on an unknown-size BEGIN, or measure first and use definite. Include nested EOCs in a parent's child-byte budget. Allocate frames for the largest depth the caller permits. |
| Document | Use whole-document or subtree measurement to size output. For source `30 04 04 81 01 AA`, the normalized encoding is `30 03 04 01 AA`. Copy the retained source span for exact revision-zero bytes. Carry the container's form when relaying events or editing a mixed tree. |
| Error handling | Handle `LIMIT`, `DEPTH`, `OVERFLOW`, `NATIVE_SIZE`, malformed input and a TRAILER diagnostic. Retry truncation with the same prefix. On short output use the published requirement. Updating logical limits requires a newly initialized descriptor. |
| Custom Format and packaging | Rebuild operation tables and C++ policies. Advertise the form, checked-content, traversal and unknown-size capabilities actually implemented. Audit layout, exports, installed headers, result/diagnostic mappings and static/shared C99 and C++17 package examples on both native widths. |

Replace tests that require BER byte-identical re-encoding with separate
assertions for field decoding, structural validation, normalized output
and copying source bytes. Include malformed high tag `9F 1C`, padded
lengths and mixed forms. Keep Fixed TLV's own wire, API behavior and
performance checks in the regression suite. [Baseline cases](ber-baseline.md)
