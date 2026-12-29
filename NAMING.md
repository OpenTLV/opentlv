# Naming conventions

These rules apply to every OpenTLV identifier in C99 and C++17: public
headers, private headers, implementations, examples, tests and benchmarks.
Names are object-based. A name states the object it belongs to, then what
it is or does. Public and private C names follow the same rules.

## Roots and domains

| Element | Form | Example |
| --- | --- | --- |
| C function | `opentlv_<object>_<verb>` | `opentlv_reader_next` |
| C type | `opentlv_<object>_t` | `opentlv_reader_t` |
| C enumerator | `OPENTLV_<ENUM>_<NAME>` | `OPENTLV_BYTE_ORDER_BIG_ENDIAN` |
| C macro | `OPENTLV_<NAME>` | `OPENTLV_NODISCARD` |
| C++ declaration | `opentlv::<name>` | `opentlv::reader` |

Core, IO and Document are libraries, not naming domains. Their declarations
share the flat roots `opentlv_`, `OPENTLV_` and `opentlv`. The library
appears only in header paths, CMake targets and export annotations.

A domain is a self-contained protocol or format family whose names would be
ambiguous among the flat names. Only a domain listed below adds a segment:
`opentlv_<domain>_`, `OPENTLV_<DOMAIN>_` and `opentlv::<domain>`. The
domain names are reserved now so that no flat name takes them first.

| Domain | C | Macros | C++ | Status |
| --- | --- | --- | --- | --- |
| BER | `opentlv_ber_` | `OPENTLV_BER_` | `opentlv::ber` | Identifier and definite-length fields |
| ASN.1 | `opentlv_asn1_` | `OPENTLV_ASN1_` | `opentlv::asn1` | Reserved |
| EMV | `opentlv_emv_` | `OPENTLV_EMV_` | `opentlv::emv` | Reserved |
| Bluetooth | `opentlv_bluetooth_` | `OPENTLV_BLUETOOTH_` | `opentlv::bluetooth` | Reserved |
| LLDP | `opentlv_lldp_` | `OPENTLV_LLDP_` | `opentlv::lldp` | Reserved |

No other domain is planned in the README scope, the milestones or the open
issues. Add a row in the change that introduces a domain. Fixed TLV is the
foundation's wire format, not a domain: `fixed_` is part of object names
such as `opentlv_fixed_format_t`.

## C identifiers

### Functions

Name a function `opentlv_<object>_<verb>`. The object is the type that the
first parameter describes. Lifecycle and editing operations use a verb, as
in `opentlv_document_insert`. A query may use the noun it returns, as in
`opentlv_document_parent`. A variant appends a suffix, as in
`opentlv_reader_next_with_diagnostic`.

An operation without an instance names the thing it produces or reads:
`opentlv_element_read` reads one element from a buffer and
`opentlv_classifier_classify` applies a classifier.

### Types and tags

Name a type `opentlv_<object>_t`. A `struct` or `enum` tag, when present,
is the type name without `_t`. Omit the tag when it would equal a function
name, as for `opentlv_result_category_t` and
`opentlv_document_source_location_t`, or when the record is never declared
before its definition.

Qualify a type by its owner when only that owner uses it:
`opentlv_document_node_t` belongs to a document and
`opentlv_diagnostic_field_t` to a diagnostic. A type that several objects
share keeps a flat name: `opentlv_event_t`, `opentlv_frame_t` and
`opentlv_kind_t` serve the Tree Reader, the Tree Writer and Document. A
callback type is `opentlv_<owner>_<member>_fn_t`, as in
`opentlv_allocator_allocate_fn_t`.

### Enumerators

Derive an enumerator from its type: drop `opentlv_` and `_t`, convert the
rest to upper case and append the value name. `opentlv_event_kind_t` has
`OPENTLV_EVENT_KIND_BEGIN` and `opentlv_document_flag_t` has
`OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS`.

`opentlv_result_t` is the one exception. Its enumerators are `OPENTLV_OK`,
`OPENTLV_END` and `OPENTLV_ERR_<CONDITION>`, because nearly every call site
tests them. Its categories follow the rule as `OPENTLV_RESULT_CATEGORY_<NAME>`.

### Macros

| Purpose | Form | Example |
| --- | --- | --- |
| Public macro | `OPENTLV_<NAME>` | `OPENTLV_C_VERSION`, `OPENTLV_SIZE_MAX` |
| Helper inside a public header | `OPENTLV_DETAIL_<NAME>` | `OPENTLV_DETAIL_HAS_STD_ATTR` |
| Helper inside a domain header | `OPENTLV_<DOMAIN>_DETAIL_<NAME>` | |
| Export annotation | `OPENTLV_<LIBRARY>_API` | `OPENTLV_IO_API` |
| Include guard | See [headers](#headers) | `OPENTLV_CORE_RESULT_H` |

Undefine a header-local helper at the end of the header where possible. The
compiler and attribute inventory, approved uses and fallbacks are documented
in the [compiler portability policy](docs/compiler-portability.md).

### Reserved forms

Never use two consecutive underscores or a leading underscore followed by an
upper-case letter. C and C++ reserve both. Never mark a private name with a
different form, such as a double underscore or a leading underscore.

### Private names

Private headers under `src/<library>/internal/` use the same rules, for
example `opentlv_document_node_create` and `opentlv_diagnostic_report`.
A helper with internal linkage that one `.c` file defines and uses may keep
a short name. Qualify it with the object when names would collide in a
combined translation unit, as in `tree_reader_close_element` and
`tree_writer_close_element`.

## C++ identifiers

Use lower-case `snake_case` for namespaces, types, functions, members and
enumerators. Use a scoped enum (`enum class`) for every finite choice.
Write template parameters in `CamelCase`, as in `Policy`. End a private data
member with an underscore, as in `cursor_`. Put implementation details in
`opentlv::detail`, or `opentlv::<domain>::detail` within a domain.

Keep supported wrapper types and functions in the flat public namespace.
Group implementation-only conversions and representation access in
`opentlv::detail` classes named for the operation or representation they
adapt, such as `structure_access`. Use static methods and grant friendship
only where a method needs private state. Keep a helper used by a single
header with its types. Put shared C++ helpers in
`include/opentlv/<module>/detail/` and private C headers in
`src/<module>/internal/`. Public interoperation overloads are listed in
the [C++ API guide](docs/cpp-api.md#types-and-c-interoperability).

### Mapping C names

A C++ name drops `opentlv_` and `_t` from the C name it wraps:
`opentlv_reader_t` corresponds to `opentlv::reader` and
`opentlv_result_category_t` to `opentlv::result_category`. An enumerator
keeps only its value name in lower case: `OPENTLV_EVENT_KIND_BEGIN`
corresponds to `event_kind::begin` and `OPENTLV_ERR_NULL_ARG` to
`result::null_arg`.

| Case | C | C++ |
| --- | --- | --- |
| Borrowed bytes gain `_view` | `opentlv_tag_t`, `opentlv_element_t` | `tag_view`, `element_view` |
| A logical count avoids `std::size_t` | `opentlv_size_t` | `logical_size` |
| A stem that is a C++ keyword gains `_type` | `opentlv_asn1_class_t` | `asn1::class_type` |
| A function whose stem names a type | `opentlv_result_category()` | `category()` |

A parameter, member or enumerator that would be a C++ keyword gains a
trailing underscore, as in `class_` or `default_`. This also applies to C
members and parameters, because C++ callers compile the C headers.

### Members and free functions

An operation on one instance is a member, as in `reader::next`. An
operation that needs no instance, or that combines values, is a free
function, as in `read` and `category`. Keep `read_length`, `write_length`
and `element_size` free because they combine field or format settings with
separate inputs. Retain the published free functions `header_size`,
`validate` and `classify` for source compatibility. New operations on a
single format, view or classifier follow the member rule.

### Platform macros

Windows headers define `min` and `max` as function-like macros unless the
consumer defines `NOMINMAX`. Never declare a function, member or variable
named `min` or `max`. Use a prefix with a noun instead, as in `max_depth`.
In a public header, call the standard functions as `(std::min)(a, b)`.
Unprefixed public names also avoid other common platform macros, such as
`ERROR`, `IN`, `OUT`, `DELETE`, `interface`, `small`, `near` and `far`.

## Lifecycle vocabulary

| Verb | Meaning | Example |
| --- | --- | --- |
| `init` | Set up caller-owned storage. The library allocates nothing. | `opentlv_reader_init` |
| `deinit` | Release what `init` acquired, but not the caller's storage. Only for an object whose `init` acquires resources. | None yet |
| `create` | Allocate and set up an object that the library owns. | `opentlv_document_create` |
| `destroy` | Release everything that `create` allocated. | `opentlv_document_destroy` |
| `copy` | Make an independent object with its own storage. | None yet |

`parse` and `finish` also produce a document. Pair every `create` with
`destroy`, and every acquiring `init` with `deinit`. In C++, a class that
owns a created object calls `destroy` in its destructor. Copying such a
class uses the C `copy` operation if there is one. Otherwise the class
cannot be copied. Use a checked `init` for borrowed cursors and a checked
factory for an owning handle. See [fallible construction](docs/cpp-api.md#fallible-construction).

## Headers

C headers end in `.h` and C++ headers in `.hpp`, side by side under
`include/opentlv/`. Derive the include guard from the path below `include/`:
`opentlv/io/reader/tree_reader.h` uses `OPENTLV_IO_READER_TREE_READER_H`.
A private header uses its path below `src/`, so
`src/core/internal/fixed.h` uses `OPENTLV_CORE_INTERNAL_FIXED_H`.

## Symbols and builds

Each shared library exports exactly the public functions of its
[inventory](tests/baselines/v0.2.0/). A static archive defines the same
external names. A private function that needs external linkage would use
`opentlv_detail_<object>_<verb>`. That form follows these rules without
suggesting the function is API. No build renames an identifier: static,
shared, Debug and Release builds of every compiler compile the same source
names. The leading underscore that Win32 adds to C symbols belongs to the
platform ABI, not the source.

## Compatibility

v0.2.0 adopts these rules and renames every v0.1.0 C and C++ name, without
compatibility aliases. The [rename map](tests/baselines/v0.2.0/renames.h)
lists the current name of each released identifier. The ABI and C++ probes
compile the unchanged [v0.1.0 inventories](tests/baselines/v0.1.0/) through
that map. See [migrating from v0.1.0](docs/api-abi.md#migrating-from-v010).

Tests and benchmarks call the library through these names. Their own
support code stays outside the `opentlv` namespace and the `opentlv_`
function root. It may follow GoogleTest naming for suites and helper types.
