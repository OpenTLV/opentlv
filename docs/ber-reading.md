# Reading BER elements

Link `OpenTLV::ber` and initialize the descriptor with inclusive limits.
The descriptor copies these settings. Rebuild consumers when upgrading to
the new descriptor, cursor and frame layouts.

```c
#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>

opentlv_result_t first_root(const uint8_t *input, size_t size, opentlv_decoded_t *item,
                            opentlv_format_diagnostic_t *diag)
{
    opentlv_format_t ber;
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_result_t code = opentlv_format_init_ber(&ber, &limits);
    if (code != OPENTLV_OK) {
        return code;
    }
    opentlv_read_frame_t scratch[32];
    return opentlv_format_decode_with_workspace(&ber, input, size, scratch, 32, item, diag);
}
```

The defaults allow 11 identifier octets, up to `UINT64_MAX` content octets
and 32 simultaneous containers. A flat read jumps over complete definite
values. Each open indefinite value needs a scan frame. A tree read enters
every constructed value and needs one traversal frame per open container.
A configured depth of zero permits primitive roots. A shortage of frames
returns `DEPTH`. Configure a larger array and restart from the retained input.

## Cursors and source ranges

| Operation | Usage |
| --- | --- |
| Flat next | Bind input and scratch with `opentlv_format_reader_init_workspace`. Each successful `next` consumes one complete root, including its trailer. The initializer without scratch accepts definite roots. |
| Tree next | Bind traversal frames with `opentlv_format_tree_reader_init`. BEGIN is available when the header is complete. ELEMENT includes the complete primitive payload. END identifies its BEGIN and publishes the completed value and trailer. |
| Skip | Use `opentlv_format_tree_reader_init_workspace` with a separate exclusive scratch array. `opentlv_format_tree_reader_skip_diagnostic` validates the remaining descendants of the current open container. Scratch includes one frame for that container. Success positions the reader at its pending END. |
| Retry | Keep the input at its original address with all exposed bytes unchanged. Pass the new total readable size to `opentlv_format_reader_extend` or `opentlv_format_tree_reader_extend` and retry. A failed operation preserves the committed position, active traversal frames and published output. |

In C++17 use `opentlv::ber::init(format, limits)`, the workspace overloads of
`decode` and `init`, and the reader's `next`, `skip` and `extend` methods.

The tree cursor's `observation` (C++ `observation()`) describes its last
successful BER event. Add the event's absolute offset to the framing offsets
to locate fields in the input. Raw `length` bytes include the first length
octet and any count octets. On a definite BEGIN the declared count is
`value_end - value_begin`. The value view is empty while its data is incomplete.
An indefinite BEGIN has no declared count. Its final extent becomes available
on END. For a complete root or END the trailer occupies `[value_end, extent)`.

For `30 80 04 02 00 00 00 00 05 00`, the first BEGIN is at offset 0.
The primitive at offset 2 borrows the two zero octets at offsets 4 and 5.
The EOC occupies offsets 6 and 7. The next root begins at offset 8.
A lone EOC octet at offset 6 gives `TRUNCATED`, field `TRAILER`,
required 2, available 1. A definite parent ending at offset 7 gives
`NESTING` at that same trailer even if more bytes are readable.

BER accepts padded definite counts. Definite emission uses the shortest
length, so callers needing the original octets should retain the source span.
For indefinite emission, see [Writing BER elements](ber-writing.md).
[Document import](document-import.md#ber-container-forms-and-source-spans)
retains each container form and can record its complete source span.

## Scan measurements

The `opentlv_ber_scan` target under `OPENTLV_BUILD_BENCHMARKS` measures flat
next, tree traversal and validated skip. It checks the extent and structural
event count and reports CPU time per encoded byte, calls, cursor bytes and
provisioned frame bytes. Fixture generation is outside the timed interval.
The matrix covers 1, 256 and 4096 primitive children at depths 1, 8, 32 and
128, with definite, indefinite and alternating containers. Each fixture is
read whole, in 64-byte fragments and one octet at a time.

Local Linux x86-64, GCC 15.2, C99, `-O3`, header-defined IO. Timings are
medians of three runs. Each row uses the same input for all three timings.

| Layout and operation | Bytes | Depth | Whole (ns/B) | 64-byte (ns/B) | One-byte (ns/B) | Frame bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Indefinite flat | 516 | 1 | 12.92 | 13.43 | 24.78 | 88 |
| Indefinite flat | 8196 | 1 | 21.31 | 22.38 | 45.04 | 88 |
| Indefinite flat | 8704 | 128 | 15.62 | 14.38 | 26.05 | 11264 |
| Indefinite tree | 8704 | 128 | 15.30 | 14.77 | 29.80 | 11264 |
| Alternating skip | 8704 | 128 | 13.92 | 15.48 | 29.72 | 22528 |

On this platform a flat cursor occupies 176 bytes, a tree cursor 384 bytes
and each frame 88 bytes. The one-byte flat scan of 8704 bytes used 8704 next
calls. The same fixture supplied whole used one call. A pending read retains
the scan position, open frames, identifier progress and completed header.
An incomplete long length waits for its announced width before conversion.
A primitive payload is borrowed directly from the input.
