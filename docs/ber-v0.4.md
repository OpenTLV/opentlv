# BER-TLV v0.4.0 public contract

**Status: proposed for review in [#254](https://github.com/OpenTLV/opentlv/issues/254).**
This is the implementation target for Core, IO and Document. The installed
v0.3.0 package implements the [bounded BER profile](ber.md). See the
[migration guide](ber-migration.md) and [validation baseline](ber-baseline.md).

## Fields

OpenTLV frames identifiers, lengths, contents and trailers according to
[ITU-T X.690 (02/2021), clauses 8.1.2–8.1.5](https://www.itu.int/rec/T-REC-X.690-202102-I/en).
Primitive payloads are opaque. An identifier carries its class (UNIVERSAL,
APPLICATION, context-specific or PRIVATE), its primitive/constructed bit and
its tag number. The raw octets in wire order are its identity.

| Field operation | Contract |
| --- | --- |
| Read one identifier | Return a borrowed raw tag and its class and kind. Raw size is the number consumed from the prefix. Low form covers 0–30. High form starts at 31 and uses most-significant base-128 groups first, with continuation on every group except the last. Reject a zero first group, high form below 31, and UNIVERSAL zero in either kind. Other classes may use zero. `9F 1C` is malformed. |
| Inspect a bare tag | Require exactly one complete identifier. Trailing octets are malformed. Numeric extraction checks every multiply/add against `UINT64_MAX`. Raw read, classify, equality, relay and Document storage work even when conversion returns `OVERFLOW`. Numeric construction writes the unique minimal identifier for the class, kind and number. |
| Read one definite length | Return the unsigned count and the consumed field width. `00`–`7F` encode their own value. `81`–`FE` introduce 1–126 big-endian count octets. Ignore leading zeroes for numeric conversion, including an all-zero long field. `FF` is malformed. Standalone definite decode rejects `80` as malformed. |
| Measure or encode a definite length | Use one octet through 127, then one count-of-octets plus the shortest big-endian count. The largest field emitted is nine octets. A standalone field may describe a value larger than the native address space. |

### C99 and C++17 field API

The standalone field operations and default limits are implemented in
`OpenTLV::ber`. Include `<opentlv/core/formats/ber.h>` in C99 or
`<opentlv/core/formats/ber.hpp>` in C++17. The limits-taking descriptor
initializer and the [flat and structural read paths](ber-reading.md) are implemented.
`opentlv_ber_class_t` takes the class values 0–3 in
wire order. `opentlv_ber_identifier_t` contains `opentlv_tag_t raw`,
`opentlv_ber_class_t tag_class` and `opentlv_kind_t kind`. Numeric extraction
takes a raw tag so callers can inspect identifiers obtained through generic IO.

```c
typedef struct {
    size_t max_tag_octets;
    opentlv_size_t max_value_octets;
    size_t max_depth;
} opentlv_ber_limits_t;

opentlv_ber_limits_t opentlv_ber_default_limits(void);
opentlv_result_t opentlv_format_init_ber(opentlv_format_t *out,
                                         const opentlv_ber_limits_t *limits);
opentlv_result_t opentlv_ber_identifier_read(const opentlv_ber_limits_t *limits,
    const uint8_t *input, size_t size, opentlv_ber_identifier_t *out,
    opentlv_format_diagnostic_t *diag);
opentlv_result_t opentlv_ber_identifier_number(const opentlv_ber_limits_t *limits,
    opentlv_tag_t raw, uint64_t *number, opentlv_format_diagnostic_t *diag);
opentlv_result_t opentlv_ber_identifier_measure(const opentlv_ber_limits_t *limits,
    opentlv_ber_class_t tag_class, opentlv_kind_t kind, uint64_t number, size_t *size);
opentlv_result_t opentlv_ber_identifier_encode(const opentlv_ber_limits_t *limits,
    opentlv_ber_class_t tag_class, opentlv_kind_t kind, uint64_t number,
    uint8_t *output, size_t capacity, size_t *written, opentlv_format_diagnostic_t *diag);
opentlv_result_t opentlv_ber_length_read(const uint8_t *input, size_t size,
    uint64_t *count, size_t *consumed, opentlv_format_diagnostic_t *diag);
opentlv_result_t opentlv_ber_length_measure(uint64_t count, size_t *size);
opentlv_result_t opentlv_ber_length_encode(uint64_t count, uint8_t *output,
    size_t capacity, size_t *written, opentlv_format_diagnostic_t *diag);
```

In `<opentlv/core/formats/ber.hpp>`, namespace `opentlv::ber` exposes
`limits`, `default_limits()`, `identifier`, scoped `tag_class` and the seven
field operations above without the `opentlv_ber_` prefix. Each operation
returns `opentlv::result` and is `noexcept`. Use `const limits&` in place
of a limits pointer, `byte_view` / `mutable_byte_view` for pointer/count
pairs, `tag_view` for a bare tag, references for required outputs and an
optional `format_diagnostic*`. `format::init_ber(const ber::limits&)`
copies its settings, as does C initialization. Copies of the descriptor
share immutable operations and own their settings.

### Limits and workspace

Start with `default_limits()` in C++ or `opentlv_ber_default_limits()` in C.
The defaults are 11 identifier octets (including the first), `UINT64_MAX`
content octets per element, and 32 simultaneously open containers. Eleven
octets cover every numeric tag and some numbers larger than `UINT64_MAX`.
Raise the raw limit to accept longer identifiers. A zero tag limit is
invalid. Zero content limit permits empty values, and zero depth permits
only primitives on structural paths. Every configured limit is inclusive.
For indefinite content, count encoded children, including their trailers;
the container's own EOC is outside its content budget.

Core and IO allocate no heap storage. Supply one typed frame per open
container on a structural read, skip, checked child write or Tree Writer
path. For a flat indefinite read supply scan frames for the open indefinite
containers. A primitive needs none. Reader/Writer initialization borrows
aligned, exclusive arrays through the last call or reset. A one-shot call
borrows scratch only during that call. Scratch beyond active frames is
unspecified. Input may be shared read-only. Source, output, live frame arrays
and output parameters must be disjoint during writes. A null byte pointer
requires a zero span size. Use a separate cursor and workspace per traversal.

On DEPTH, distinguish a frame shortage by comparing capacity with the
configured limit. For a one-shot operation, supply more entries and retry.
For a live cursor, restart with sufficient frames and replay committed
events from the retained input (or into a fresh output buffer). To raise a
configured limit, initialize a new descriptor and restart. A failed
Document import publishes no handle and releases its staged allocations.

## Flat and structural reading

Generic Format dispatch supplies a header operation and rules for detecting
a trailer at a child boundary, plus the framing form on each decoded item.
BER supplies the callbacks. Readers, writers and Document dispatch through
Format capabilities. A definite item carries a declared count (including
zero). An indefinite constructed item carries a distinct form and an absent
declared count. `UINT64_MAX` is a valid count. Both forms expose the raw
length field. A complete item also exposes the actual value interval,
trailer interval and complete extent, measured from its first tag octet.

### Generic API changes

These are shared operations on Format, flat/tree cursors and Document.
Each C entry point returns `opentlv_result_t`; its C++17 counterpart returns
`opentlv::result` and is `noexcept`. The built-in BER initializer is the
only format selection step in either interface.

| C99 entry point / C++17 operation | v0.4.0 inputs and outputs |
| --- | --- |
| `opentlv_format_decode` / `format::decode`; `opentlv_format_reader_next` / `format_reader::next` | One-shot decode takes input and scan workspace. Cursor init binds that workspace and input. Both publish a complete decoded item and optional diagnostic. |
| `opentlv_format_tree_reader_next`, `opentlv_format_tree_reader_skip` / `format_tree_reader::next`, `skip` | Bind traversal frames and separate continuation storage at init. Next publishes one event. Skip accepts an optional diagnostic. |
| `opentlv_format_reader_extend`, `opentlv_format_tree_reader_extend` / reader `extend` | Take a new readable byte count at the bound base, including the complete old prefix. A decrease is invalid. Retry the pending `next` or `skip` after extension. |
| `opentlv_format_measure` / `format::measure` | Add the per-element form to the tag, kind and logical content count. Return prefix/value/trailer measurement. |
| `opentlv_format_measure_checked`, `opentlv_format_encode` / `format::measure_checked`, `encode` | Take element, optional kind, form and scan workspace. Checked measure returns total logical extent. Encode adds a mutable destination and native written count. Both accept a diagnostic. |
| `opentlv_format_writer_write`, `opentlv_format_tree_writer_write` / writer `write` | Flat write takes element and form with scan workspace bound at init. Tree write takes event, form and optional content budget on BEGIN. For END, use the saved form. Writer `extend` operations take the new capacity at the bound base. |
| `opentlv_document_node_form`, `opentlv_document_set_form` / `document::node_form`, `set_form` | Query the node's form or set a constructed node's form. Primitive nodes always report definite. A request to set indefinite on a primitive returns INVALID_ARG. Generic parse, measure and encode use this metadata for either a forest or a subtree. |

Use the C form values `OPENTLV_FORM_DEFINITE` and `OPENTLV_FORM_INDEFINITE`
and C++ `opentlv::form::definite` and `opentlv::form::indefinite`. A null C form option
selects definite on encode, append and BEGIN. In C++ this is the default
argument. An absent BEGIN budget is independent of the form option.

| Operation | Publication and validation boundary |
| --- | --- |
| Flat decode / Reader next | Return one complete element. For definite length, check the header, limits and complete extent, then expose the contents as a borrowed span. For indefinite length, scan child headers, jump over complete definite bodies and descend through indefinite children to find the matching EOC. A successful flat read makes no assertion about descendants inside an opaque definite body. |
| Tree Reader next | Emit BEGIN once its header and enclosing bounds permit it. Return tag, form, offset, depth and optional declared count. BEGIN does not require the entire subtree. ELEMENT carries a complete borrowed primitive. END identifies its BEGIN and publishes final source ranges, including the trailer. END is an event distinct from the exhausted-reader result. |
| Tree Reader skip | After BEGIN, consume and validate the remaining descendants with the same iterative walker used by next. On success the next event is that container's END. Import and checked child preflight also validate descendants of definite containers. |
| Resume | Extend the contiguous input prefix at the same base with identical existing bytes and a larger readable count. Resume retries the pending operation. Preserve absolute offsets and completed events. Flat one-shot decode can restart from byte zero. |

Only a constructed identifier may take `80`. At a child boundary of its
innermost open indefinite container, `00 00` closes exactly that container.
In every other element position UNIVERSAL zero is malformed. In an
indefinite container `00` followed by a nonzero octet is a malformed
trailer. Treat zero octets inside a primitive as payload. A definite
ancestor's end is a hard boundary even when additional outer bytes are
available. Its last two octets may be a descendant's EOC if that EOC fits.

Tree traversal needs one pass and O(depth) frames. On incomplete input,
committed cursor position, active traversal frames and the caller's output
event stay intact. A resumable flat scan or transactional skip uses a
separate caller-supplied continuation (one scan frame per active scan level)
to retain the speculative position, partial field and boundaries until
success or reset. Completing another byte of an identifier or padded length
must not restart the subtree. Borrowed views require the prefix to stay
alive at its original address. This API supports incremental availability in
one retained buffer. It has no chunk disposal, scatter/gather input or
partial primitive delivery.

## Writing and preflight

See [Writing BER elements](ber-writing.md) for the implemented C99 and C++17
entry points, workspace requirements and measured copy counts.

Generic write options select `definite` (default) or `indefinite` per
constructed element. A separate optional child-byte budget on BEGIN gives
an exact encoded content size. C passes a form enum and a nullable pointer
to `opentlv_size_t`. C++ passes the corresponding scoped enum and
`std::optional<logical_size>`. The primitive write accepts only definite form.

| Operation | Decision |
| --- | --- |
| Format measure / emit | Measure takes tag, kind, form and logical content count. Return prefix, content and trailer sizes after checked arithmetic. Emit receives only prefix and trailer destinations. Neither operation has the child bytes. Successful measurement alone authorizes no append of supplied constructed content. |
| Flat checked size / encode / Writer append | The checked path takes the complete element, chosen form and scan workspace. Validate *all* supplied constructed children as a complete sequence before capacity checks or emission. Reject a free EOC, partial child or overrunning child. Copy accepted encoded children verbatim, then add precisely one EOC for an indefinite outer item. Checked size returns the exact extent. Encode and append use the same preflight. Existing generic write entry points default to definite and route constructed bytes through this check. |
| Tree Writer measured BEGIN | Validate tag, kind, depth, declared budget and representable extent against ancestors and output capacity before writing the header. Each child consumes its encoded extent. END requires an exact match and emits the trailer selected at BEGIN. |
| Tree Writer unknown-size BEGIN | Indefinite form supports an absent budget. Reserve space for its EOC and each open ancestor's promised trailer before accepting content. Write the header once and stream successful child events into the destination. A definite BER BEGIN without a budget returns `UNSUPPORTED`: measure children first or choose indefinite. A Fixed writer may support in-place finalization through its own capability. |

Successful events commit individually. A failing event, size check or append
leaves the cursor, active frames and every destination octet as they were
before that call. Underfilled measured END leaves the frame open for more
children. A capacity failure can be retried after extending the writable
span at the same base, preserving the committed prefix. Frames track the
nearest enclosing byte limit and reserved trailers. Closing a container
requires no shifting, recopying or rescanning its children. Finish requires
all frames closed. One frame per open container suffices for event writing.

## Error precedence and diagnostics

The names below denote `OPENTLV_ERR_*` results. A supplied format diagnostic
always receives the result and explicit presence flags. Field offsets are
relative to the one-shot input or to the start of the cursor buffer, including
bytes from earlier roots. Report TAG, LENGTH, VALUE, TRAILER (EOC) or ELEMENT
(short destination). Offset identifies the start of the failing field.

1. Validate required pointers, then option values, cursor/event state and
   capability. Return `NULL_ARG`, `INVALID_ARG`, `NESTING` for an unmatched
   writer END or `UNSUPPORTED`, as applicable. Empty flat input at a root
   boundary gives `OPENTLV_END`; an empty standalone field is truncated.
2. Process fields in wire order. At each field, use only bytes inside the
   nearest definite boundary. Reject a known syntax violation as `MALFORMED`.
   A continuation that necessarily exceeds the configured raw width gives
   `LIMIT`. Once a long-form length announces a count, require its entire
   field before numeric conversion. A field that cannot fit a known parent
   gives `NESTING`; a shortage in the supplied prefix gives `TRUNCATED`.
3. Check numeric conversion and logical sums (`OVERFLOW`), configured
   content size (`LIMIT`), definite parent budget (`NESTING`), native extent
   (`NATIVE_SIZE`), then actual value availability (`TRUNCATED`). Apply a
   depth check at descent (`DEPTH` for configured depth or insufficient
   frames). Exceeding an indefinite content limit is reported as soon as the
   next child's extent or bytes prove it. Never cast or form a pointer before
   checking its range.
4. On writes, validate the entire proposed event or supplied child sequence
   before testing destination capacity (`BUFFER_TOO_SHORT`). A short output
   publishes the exact native requirement for this call and available capacity
   at the write offset. Other failures preserve the size output. Successful
   writes publish actual size. Only a diagnostic and documented retry scratch
   may otherwise change on failure.

Report available bytes clipped at the hard boundary. For shortage, give the
required field width if known (two for an EOC, announced width for a long
length, declared count for a definite value). For an unterminated high tag
the final width is unknown. Malformed input has no required count. When the
reader reaches the input end at an indefinite child boundary, diagnose a
missing trailer there, required two, available zero. A lone first EOC octet
has available one. Reaching a definite ancestor's end in either case gives
`NESTING`. Success, ordinary exhaustion and argument errors carry field NONE
and no offset or counts.

## Document representation

See [Document import](document-import.md#ber-container-forms-and-source-spans)
and [mixed BER encoding](document-encode.md#mixed-ber-encoding) for the implemented interfaces.

Import validates the complete forest, owns raw identifiers and primitive
payloads, and records the form of each constructed node. A new container
defaults to definite. A per-node form edit is transactional and participates
in revision and size propagation. A source location is an observation of the
input, including the complete trailer. BEGIN alone cannot give a complete
indefinite source span; the builder finalizes it on END.

Measure and encode (whole forest or selected subtree) use the stored forms,
raw identifiers, opaque primitive bytes and shortest definite lengths.
Changing form, payload or child list recomputes the child's encoded extent
and propagates header-width changes to every affected ancestor before the
edit commits. On any failure, revision, handles and cached sizes survive.
Read-only measure and encode use cached home sizes or caller-supplied typed
workspace for destination sizes and write frames, with zero allocations.
BER drops the `SIZE_PRESERVING` capability.

For exact bytes, retain the original immutable input and copy the flat
extent or the recorded source span of a revision-zero imported subtree.
For an untouched whole import, copy the original input. Document owns
semantic content and form. Exact source copying requires the caller's bytes.
After edits, surviving source spans still identify the original bytes;
serialization always uses current node content. Exact-copy and normalized
encoding are distinct operations even at revision zero.
