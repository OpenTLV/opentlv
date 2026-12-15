# Generic format Core

Link `OpenTLV::core` and include `<opentlv/core/format.h>` in C99 or
`<opentlv/core/format.hpp>` in C++17. The six [C entry points](../tests/abi/format-functions.inc)
construct a descriptor for Fixed TLV or a custom format, classify a raw
identifier, decode one bounded element, measure its wire size and encode it.
The [generic IO cursors](structural-io.md#generic-format-cursors) use the descriptor
for flat and structural operations. The released Fixed entry points use the
specialized Fixed operations. The [prototype measurements](format-performance.md) cover both paths.

The [bounded definite-length BER profile](ber.md) supplies a descriptor with
intrinsic classification and variable-width framing through `OpenTLV::ber`.

## Decode a Fixed element in C99

```c
#include <opentlv/core/format.h>

int main(void)
{
    const opentlv_fixed_format_t fixed = {{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const uint8_t bytes[] = {0, 0x85, 1, 0xaa};
    opentlv_format_t format;
    opentlv_decoded_t item;
    if (opentlv_format_init_fixed(&format, &fixed) != OPENTLV_OK ||
        opentlv_format_decode(&format, bytes, sizeof bytes, &item, NULL) != OPENTLV_OK)
        return 1;
    return item.element.tag.size == 2 && item.element.tag.data[0] == 0 &&
           item.framing.extent == 4 && item.element.value.data[0] == 0xaa ? 0 : 1;
}
```

Construction copies the Fixed settings and validates the complete header width.
Copying a descriptor preserves its configuration. The decoded tag, value and
raw length borrow the input. All offsets are native and relative to the first
byte of the encoding. The value occupies `[value_begin, value_end)`. The next
encoding starts at `extent`, after any trailer. A present empty value points
at its position, which may be one past the input. A missing length field has
a null view and zero size. Only `has_kind == 1` supplies intrinsic classification.

For measurement, pass the identifier bytes, a logical 64-bit value size and an
optional structural kind. No payload storage is required. Core checks that
the measured prefix holds the identifier, the value size is preserved and
prefix + value + trailer fits the logical domain. Encoding also validates the
native value view, converts the total to a native extent, checks capacity,
emits both framing spans and copies the payload once. Fixed TLV accepts any
positive native tag width whose header fits and 1–8 length octets in either
byte order.

The C++17 `measure` and `encode` methods accept an omitted kind,
`kind::primitive` or `kind::constructed`. Any other kind returns
`result::invalid_arg` before dispatch. Measurement, destination bytes and
the written count are preserved. If supplied, the encode diagnostic reports
the error with an empty field and zero counts.

## Custom operations

The Core engine owns view publication, checked measurement and encoding into
a bounded buffer. Fixed uses its immutable operation table as an internal
identity. Core can call its wire operations directly because they construct
valid framing or return an error. For custom tables, Core validates the
callback's status, framing, diagnostics and classification before publishing
views. Both paths check the complete logical size, including any trailer,
before publishing a measurement. Encoding reuses this measurement step,
checks native capacity and copies the payload after successful framing.

`opentlv_format_init` borrows a constant operation table and context. Keep both
at stable addresses until the last use of every descriptor copy. The optional
`validate` callback checks context settings before publication. Declare at
least one operation. Each decode, classify, measure or emit flag requires its
matching callback, and each supplied operation requires its flag.

| Promise | Required operations or promises |
| --- | --- |
| Emit | Measure |
| Structural read | Decode with a contiguous child interval. A caller supplies the kind policy when classify is absent. |
| Measured BEGIN | Emit. The identifier, kind and child byte count determine both framing spans. |
| Unmeasured BEGIN | Built-in Fixed TLV only. It can finalize its fixed-width length in place. The custom operation table has no reservation or finalization callbacks, so custom initialization rejects this flag with `OPENTLV_ERR_INVALID_ARG`. |
| Size-preserving re-encoding | Decode and emit. Re-encoding unchanged semantic content preserves its complete extent recursively. |

Callbacks must give repeatable results for equal inputs, allow concurrent
reads of the context, respect all span bounds and retain no call-local
pointers. Separate source, destination, output records and live context.
A decoder supplies relative offsets. Core checks progress, containment,
field disjointness and intrinsic classification before deriving pointers.
A diagnostics-aware callback may report a field with independent presence
flags for offset, required count and available count. Absent quantities
are zero. A known offset may equal the input size and a known available
count must fit the remaining input. Core publishes diagnostics on every
decode or encode call that requests them.

| Outcome | Publication |
| --- | --- |
| Successful initialization, classification, decode or measurement | Replaces the corresponding output. Empty input returns END and preserves the decoded element. |
| Missing capability | A valid descriptor returns `OPENTLV_ERR_UNSUPPORTED` and preserves the operation’s output. |
| Preflight failure | Preserves output bytes and result storage. Short output publishes the required native size and, if requested, both diagnostic counts at offset zero. |
| Custom rejection | Validation, classification, decode and measurement can report null or invalid argument, invalid tag size, invalid length, malformed framing, limit, overflow or native-size failure. Decode can also report truncation. |
| Invalid callback status or output | Returns `OPENTLV_ERR_CALLBACK`. This includes callback END, unknown statuses, invalid extents or kinds, and a classification rejection or disagreement after a successful decode. |
| Emission after successful measurement | The emitter must succeed and write exactly its prefix and trailer, including reporting zero for an empty trailer. A status or count violation preserves the written count and prevents payload copying. Bytes a faulty emitter already wrote cannot be restored by Core. |

## Bind a C++17 policy

`opentlv::format::init<capabilities>(policy)` accepts a stable lvalue policy.
Provide a const, `noexcept` validation member and members for the declared
operations, each returning `opentlv::result`. The adapter supplies a static
operation table and borrows the policy. Combining capabilities uses `|`.
The following policy provides classification from a bare identifier.

```cpp
#include <opentlv/core/format.hpp>

struct identifier_policy {
    opentlv::result validate() const noexcept { return opentlv::result::ok; }

    opentlv::result classify(opentlv::tag_view tag, opentlv::kind &out) const noexcept
    {
        out = (tag.data[0] & 0x20) ? opentlv::kind::constructed : opentlv::kind::primitive;
        return opentlv::result::ok;
    }
};

int main()
{
    const identifier_policy policy{};
    opentlv::format format;
    const std::uint8_t identifier[] = {0x20};
    opentlv::kind role{};
    if (format.init<opentlv::format_capability::classify>(policy) != opentlv::result::ok ||
        format.classify({identifier, 1}, role) != opentlv::result::ok)
        return 1;
    return role == opentlv::kind::constructed ? 0 : 1;
}
```

The [C++ header](../include/opentlv/core/format.hpp) gives the decode,
measure and emit member signatures. The [contract tests](../tests/core/format_test.cpp)
exercise an identifier after a leading framing byte, a one-byte trailer,
disjoint output spans and both count and status failures.
