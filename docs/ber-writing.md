# Writing BER elements

Use `OpenTLV::ber` with the generic Format and IO APIs. Choose the form for
each constructed element. Definite is the default and is required for primitive
elements. The identifier supplies the primitive/constructed bit. When a kind
is supplied, it must agree with the identifier.

## Appending encoded children

This C99 function appends an indefinite SEQUENCE containing an OCTET STRING.
The two zero payload bytes are ordinary primitive content. The writer emits
`30 80 04 02 00 00 00 00`. Only the last two bytes close the SEQUENCE.

```c
#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>

opentlv_result_t append_sequence(opentlv_format_writer_t *writer,
                                 opentlv_format_diagnostic_t *diag)
{
    static const uint8_t sequence = 0x30;
    static const uint8_t children[] = {0x04, 0x02, 0x00, 0x00};
    const opentlv_element_t element = {{&sequence, 1}, {children, sizeof children}};
    const opentlv_form_t form = OPENTLV_FORM_INDEFINITE;
    return opentlv_format_writer_write_form(writer, &element, &form, diag);
}
```

Initialize the writer with `opentlv_format_writer_init_workspace`, its BER
descriptor, a destination and exclusive read frames. Allow one frame per
simultaneously open container **within** the supplied children. The outer
element counts toward the configured depth limit and needs no scratch frame.
An empty container or a sequence of primitive children needs zero frames.

- `opentlv_format_measure_form` computes prefix, content and trailer sizes
  from the tag and logical content count. It needs no readable payload.
- `opentlv_format_measure_checked` verifies every child boundary and returns
  the complete encoded extent. `opentlv_format_encode_form` and writer append
  perform this check independently before touching the destination.
- A free EOC, a child crossing a definite parent or a partial field fails
  preflight even at zero output capacity. A valid sequence is copied once,
  including padded child length fields. Newly emitted definite lengths use
  the shortest representation.
- Use disjoint input, output and scratch. Failure preserves output bytes,
  position and active write frames. Child validation may overwrite scan
  scratch. Child diagnostic offsets index the supplied child sequence and
  include the append position for a cursor. Short output reports field
  `ELEMENT`, the write position, required bytes and available bytes.
  One-shot encoding also returns the requirement in `written`.

## Building a tree with events

Initialize `opentlv_format_tree_writer_t` with one caller-owned write frame
per open container. For `opentlv_format_tree_writer_write_form`, pass the
form and an optional exact content byte count on BEGIN. For an ELEMENT,
pass its primitive bytes and a null count. For END, pass null for both options.

| BEGIN form | Content count | Behavior |
| --- | --- | --- |
| Definite | Known | Write the shortest definite header. END requires an exact match. |
| Definite | Unknown | Return `UNSUPPORTED` before writing. |
| Indefinite | Known | Write the indefinite header, enforce the exact count and reserve two bytes for EOC. |
| Indefinite | Unknown | Write the indefinite header and reserve its EOC. Each child must fit all enclosing budgets and the content limit. |

Each child consumes its full encoded extent, including its own trailer.
Space promised to an enclosing EOC is unavailable to children. END writes
the current container's EOC only when that container is indefinite.
An unmatched END or an early END of a measured BER container gives
`NESTING`. Retry after supplying any missing child. On short output,
extend the capacity at the same buffer address with
`opentlv_format_tree_writer_extend` or `opentlv_format_writer_extend` and
retry the same operation. The caller must own the enlarged writable span.

In C++17, `format::measure_checked` and the form-taking `format::encode`
overload accept the scan frames. Bind flat scratch with `format_writer::init`.
For a tree, `writer.write(begin, form::indefinite)` opens an unknown-size
container. Inside it, `writer.write(begin, form::definite, 2)`, a zero-length
NULL element and two calls to `writer.write(end)` produce
`30 80 30 02 05 00 00 00`. Call `finish()` to check that all containers closed.

## Copy, traversal and storage measurements

The `opentlv_ber_write` benchmark checks equal output for an alternating
tree and a checked flat append at depths 1, 8, 32 and 128 with primitive
payloads of 1, 128 and 4096 bytes. Allocation in the driver sets up the
fixtures. The library uses caller storage. The instrumented Linux build
counts header callbacks, payload copies and bytes copied during tree close.
The stack column samples callback-to-caller address distance in bytes. It
describes this build and does not bound total process stack use.

```sh
mkdir -p build/issue_257
cc -std=c99 -O2 -fno-builtin-memcpy -DOPENTLV_BENCH_WRAP_MEMCPY \
  -Iinclude benchmarks/ber_write.c src/core/*.c -Wl,--wrap=memcpy \
  -o build/issue_257/ber_write
build/issue_257/ber_write
```

Representative Linux x86-64 results with GCC 15.2 and a 4096-byte payload:

| Operation | Depth | Wire bytes | Caller frame bytes | Child headers parsed | Payload copies × bytes | Bytes copied on END | Sampled stack bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Tree | 1 | 4104 | 64 | 0 | 1 × 4096 | 0 | 697 |
| Flat | 1 | 4104 | 0 | 1 | 1 × 4100 | — | 1449 |
| Tree | 128 | 4612 | 8192 | 0 | 1 × 4096 | 0 | 697 |
| Flat | 128 | 4612 | 11176 | 128 | 1 × 4608 | — | 1449 |

Across the matrix, the tree parsed zero child headers. Flat append parsed
one header per supplied descendant. Its single payload copy included all
encoded children. The tree copied its leaf once and copied zero bytes on END.
