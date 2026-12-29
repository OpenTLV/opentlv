# Generic format contract for v0.3.0

**Approved in [#206](https://github.com/OpenTLV/opentlv/issues/206#issuecomment-7700829296).**
The release decision is to keep Fixed TLV and add one bounded definite-length
BER framing profile. The [generic Core implementation](format-core.md) covers
the C99 operations, C++17 policy boundary and Fixed adapter. The
[v0.2.0 API inventory](../tests/baselines/v0.2.0/) describes the released API.

## What v0.2.0 depends on

| Surface | Current contract and dependency to address |
| --- | --- |
| Core | Tag and raw length are borrowed native byte spans. Value has a logical `uint64_t` count. Element pairs tag and value. Fixed TLV accepts any positive native identifier width and 1–8 length octets in either byte order. Tag bytes, including leading zeroes, are significant. Header size is constant per configuration. [Fixed TLV](fixed-tlv.md) |
| Flat IO | One-shot and cursor reads bound the complete value before publishing borrowed views. Writes measure through Core, write the fixed length and copy the bytes. Cursors copy the format. Empty input, short output, cursor position and diagnostic field precedence have observable behavior. [Reader and writer contracts](fixed-tlv.md) |
| Structural IO | Tree Reader calls the flat read within the current parent limit, classifies the tag, and reconstructs END from the frame and constant header width. Tree Writer calls flat write for ELEMENT and an empty BEGIN, checks growth and backpatches the fixed-width length on END. Both use caller-owned frames. [Traversal and construction](structural-io.md) |
| Document | Parse and wire-backed edits use Tree Reader. The builder copies events into owned storage. A node block contains links, a document-width tag, primitive bytes and optional location. Ancestor accounting assumes constant header size. Destination measurement uses the difference in length widths. Encode measures first and emits through Tree Writer using stored kinds. [Storage](document.md), [import](document-import.md), [encoding](document-encode.md) |
| C and C++ boundary | The released header list covers Core field/format primitives, views, result and diagnostics, structural types, IO cursors, Document options, builder/import and encode. The umbrellas and header-only C++17 wrappers expose subsets of those APIs. C signatures, record layouts, enum values, exports and C++ signatures have inventories. [Headers](../tests/baselines/v0.2.0/headers.txt), [ABI checks](api-abi.md), [ownership](c-ownership-lifecycle.md) |

Core and IO use no heap. Document writes use its selected allocator. Navigation,
measurement and serialization make zero allocator requests. Imported bytes are
owned by Document. A surviving node keeps its address and its tag and payload
views. Source locations, when enabled, describe the input at import time.

## One element and its boundaries

The semantic element remains a raw, nonempty identifier and a contiguous value.
Identifier equality compares length and octets in order. A constructed value
is a sequence of complete child encodings. Flat IO can copy it as opaque bytes.
Kinds and source observations are separate from the element view.

Decode accepts a bounded input starting at the first byte of one encoding.
On success it returns native offsets relative to that start:

| Result | Invariant |
| --- | --- |
| Complete extent `E` | `0 < E <= input.size`. The next element starts at `E`. |
| Value interval `[V, W)` | `0 <= V <= W <= E`. The prefix occupies `[0,V)`, trailing framing occupies `[W,E)`, and `W - V` equals the logical value length. |
| Identifier interval | A positive, checked subspan of the prefix. The tag view points into that interval. |
| Optional observations | An intrinsic kind when the format supplies one. A requested raw length-field span lies wholly within the prefix and is disjoint from the identifier. A format can omit a length field. |

These byte-span requirements bound the v0.3.0 API. Packed tag and length
fields that share an octet, implicit identifiers with no wire bytes, and
tags that require transformation to obtain the semantic identifier are
outside its scope. Supporting them would require a separate representation
contract specifying field boundaries and the lifetime of any derived tag.

Core derives pointers from validated offsets. A present empty value has a
zero-length interval at a known position. Every complete parent, including its
trailing framing, must fit before BEGIN is returned. Decode need only validate
the parent's own framing at that point. On descent the reader bounds children
by `W`. At `W` it emits END with the BEGIN element, depth and offset and
resumes at `E`. Skip moves to the pending END without parsing children.
Offset zero is the first byte of the encoding, including for a format whose
identifier starts later. Both release profiles have an empty trailer.

## Operations, capabilities and callbacks

Core validates a descriptor at construction. It contains an immutable
operation table, configuration and the capability groups below. Built-in
configuration is copied by value. For a custom format the table and constant
context are borrowed at stable addresses until the last cursor, builder or
Document using them is destroyed. Copying a descriptor copies that borrow.
There is no registry, heap allocation or context destructor in Core or IO.
Callbacks may read the context concurrently and must give repeatable results
for equal inputs. They must respect span bounds, retain no call-local pointers,
avoid reentering the active object and contain exceptions at the C boundary.

| Capability | Operation and checks |
| --- | --- |
| Bounded decode | Decode one complete element and report the extents above. Core handles exhaustion at an empty element boundary. On a nonempty slice success requires progress. |
| Intrinsic classification | Given only the format configuration and the complete identifier octets, validate the identifier and return primitive or constructed. The operation needs neither a framed element nor a value. Fixed TLV omits this capability. The BER profile supplies it. |
| Logical measurement | Given identifier bytes, value byte count and optional structural kind, validate representability and return prefix size, value size and trailer size. Measurement can inspect the tag and never needs payload storage. Check that the value count is preserved and the sum fits the logical domain. |
| Measured emission | Requires measurement. Given the same inputs and the exact preflighted sizes, emit prefix and trailer into disjoint exact spans. Core copies a primitive or flat payload once. Reported emission counts must match measurement. |
| Structural read | Requires bounded decode and a way to resolve kind. Every child resides in one contiguous value interval. |
| Structural write with known value size | Requires measured emission and kind validation. The caller supplies the constructed value size at BEGIN. This works for both release profiles. |
| Structural write with unknown value size | An optional extension for a format that can reserve an empty prefix and finalize it in place at the same width, with checked ancestor growth. Fixed TLV supports it. The bounded BER profile requires a measured BEGIN. |
| Size-preserving re-encoding | Optional guarantee for a configuration supporting decode and measured emission. For every accepted element, re-encoding its unchanged semantic content under that configuration preserves its complete encoded size. For constructed elements the guarantee applies recursively to every child. |

A descriptor must declare at least one operation, supply every callback
required by its groups, and satisfy their dependencies. Reject unknown flags,
invalid settings and contradictory declarations at initialization. A valid
decode-only descriptor can initialize a reader. Opening a writer with it
returns unsupported operation before touching the cursor, output or frames.
Document creation requires home measurement and a kind policy. Parse adds
structural read. Encoding requires a destination with measured structural write.

Decode and measure callbacks fill local results. Core validates their status,
kind, span bounds, field presence, nonoverlap and counts before publishing.
Unknown results, END from a callback, impossible offsets or success with an
inconsistent measure are callback contract errors. Failures must leave caller
bytes unchanged. For emission, **all fallible validation happens in preflight**.
After a successful preflight the callback must write exactly its spans and
succeed for identical inputs. Validate the returned counts before advancing a
cursor. A custom emitter that modifies its destination and then violates this
contract can be detected for a count/status mismatch, but its writes cannot be
rolled back by an allocation-free wrapper. The no-partial-write guarantee
requires a conforming callback. Output, input, context and live workspace
must meet the existing disjoint-storage rules.

For a format with intrinsic classification, every successful decode must
report the kind that classification returns for the decoded identifier.
A rejected identifier, missing kind or disagreement after a successful decode
is a callback contract error. Core checks this before publishing the element.
For a standalone classification failure the kind output is preserved.

Tree Writer classifies the supplied identifier before accepting BEGIN or
ELEMENT. Document uses the same operation when creating or replacing a node
from semantic input. If the format lacks intrinsic classification, these
operations and Tree Reader use the caller's classifier. When both policies
apply, the caller may reject the identifier and an accepted kind must agree
with the intrinsic kind. Reject an event or requested node kind that conflicts
with the resolved kind before mutating state. Flat IO never invokes the
application classifier. Document records the resolved kind and uses it during
read-only measurement and encoding, checking the destination's intrinsic
classification without calling the application classifier.

## Sizes, results and diagnostics

Use the logical unsigned 64-bit domain for value lengths, measured framing
and their sum. Check each addition before performing it. Use `size_t` for
buffer extents, offsets, capacities, pointer arithmetic and workspace counts.
Check logical-to-native conversion only when the operation needs a native
extent. On decode compare a declared value length with the bounded remainder
before narrowing it. A Fixed eight-byte length of all ones with no payload
is truncation even on Win32. For subspans check start against the limit and
length against the remaining extent before forming an end offset or pointer.

| Outcome | Meaning and publication |
| --- | --- |
| OK / END | Publish the successful result. END means sequence exhaustion at a boundary and preserves the element and cursor. |
| Truncated / nesting | A root needs more bytes. The same shortage inside an already complete parent crosses its boundary and becomes nesting. |
| Malformed framing / invalid identifier or length | The supplied bytes violate the selected wire profile, or the requested element cannot be represented in it. Preserve specific Fixed tag-size and length results. |
| Unsupported operation | A valid format lacks the requested capability, for example unknown-size BER BEGIN. This is separate from rejecting wire bytes under the selected profile. |
| Bad argument / callback contract | Null required pointers, incoherent descriptors, invalid states, kind conflicts or invalid callback outputs. A classifier's documented rejection propagates. |
| Overflow / native size | Checked arithmetic exceeds its result domain, or a valid logical quantity cannot be narrowed to the requested native extent. |
| Short output / workspace / limit / allocation | Distinguish required output capacity, insufficient scratch or depth, configured Document limits and allocator refusal. A one-shot write or Document encode with short output reports the required native size. |

Retain the released result values and categories. Give unsupported operation
its own result and category, malformed framing a malformed-data result, and
callback contract errors an invalid-argument result. Preserve the released
Fixed entry points' error precedence, diagnostics and output exceptions,
including the consumed prefix on a truncated low-level length read.

An optional extended diagnostic reports result, field (including framing),
position, required and available counts with independent presence flags.
Use logical counts for octet quantities and native offsets for positions.
Known zero available is distinct from an unknown required length. A format
reports positions relative to its slice. IO adds the slice's start once to
produce offsets from the original buffer, including on nesting errors.
Report the first byte of the affected field or, for short output, the start
of the proposed write. A known missing field can start at the exclusive end.
Check diagnostic ranges before rebasing. A simple call needs neither diagnostic
storage nor per-element source metadata.

## Writing a constructed value

For measured BEGIN, preflight the identifier, kind, declared child byte count,
depth, complete encoded extent, enclosing value budget and output capacity.
Emit the final prefix and any length-dependent trailer into their measured
positions at BEGIN. This capability requires both to be determined by the
identifier, kind and value size alone. Each open frame records the child
limit and complete end. The caller's BEGIN tag need only live through the
call. A child that would exceed the declared budget fails before
writing. END with outstanding bytes fails without popping the frame. The
caller can supply a missing child and retry END. A successful END skips the
already-written trailer and advances to the complete end.

One caller-owned frame per open container suffices for the release profiles.
No recursive stack, payload staging or shifts of previously written children
are required. The Fixed unknown-size path retains in-place length backpatching
and its existing growth checks. Requesting unknown-size BEGIN on the BER
profile fails before writing.

A reader may relay the decoded value extent as the size for measured BEGIN
when the destination uses the same configuration, the subtree is unchanged,
and the descriptor guarantees size-preserving re-encoding. Both release
profiles qualify. A custom format can accept two length-field widths for a
child and emit only the shorter one. Its parent's decoded value then includes
bytes the writer will omit, even with the same descriptor. Without the
guarantee, measure the children in the destination configuration and sum
their complete encoded sizes before BEGIN. Use the same rule for a changed
subtree or destination configuration.

A failed event preserves cursor, active frames and destination. Earlier
successful events remain in the buffer. Complete roots preceding an open
root are committed, and finish succeeds only with no open root.

## Document accounting, source and workspace

Each node owns its exact identifier and primitive bytes. Its cached sizes
describe the home format. A constructed node's home value size is the sum of
its children's **complete** home extents. On an edit, measure the affected
node and propagate each new complete size up to the root, subtracting the old
contribution before adding the new one. Check each wire limit, the document's
native encoded-size limit, node count and constructed depth before commit.
Prepare detached storage with the document allocator. On failure release it
and preserve links, sizes, handles, views, revision and outputs. A committed
edit increments the revision once. Parse publishes a complete document at
revision zero. A failed builder event preserves its pending tree for retry.

Import computes home sizes by the same measurement rule. For a format that
normalizes accepted encodings, the cached home size can differ from the
recorded source extent even immediately after parse.

An optional source observation carries a present flag, original start and
complete encoded extent. Parse obtains it from decode, including any trailer.
A builder takes the source span explicitly when available and checks its end.
Constructing a node from semantic bytes alone supplies no source. Preserve the
import operation's documented origin, including buffer-relative subtree offsets.
Surviving nodes retain their historical spans across edits and transcoding.
Keep this information outside the ordinary element/event and omit its per-node
storage when recording is disabled. The Fixed location accessor retains its
released absent convention.

The default destination is the home format. A different destination keeps
raw identifiers, stored kinds, payload bytes, sibling order and duplicates.
Each selected node must be representable. Report an incompatible tag, kind
or length before emitting bytes. Document limits govern home storage. A
larger destination encoding can exceed the home byte limit if it fits the
destination's wire and native ranges and the caller's output.

For all roots or one selected subtree, use the following bounded plan:

1. In the home format use cached sizes. For a general destination walk the
   selection in postorder and measure each parent from the complete destination
   sizes of its children. The empty selection measures zero. A descriptor
   copied from the document can reuse the home accounting. For custom
   descriptors, require the same table and context identity for that fast
   path. Built-in configurations compare by value.
2. Provide a scratch-requirements query for the selection. For a general
   destination allow one accumulator frame per open constructed node during
   measurement. Encoding additionally allows one saved size per selected
   constructed node in preorder, so emission can consume its plan in one pass.
   The query uses a nonrecursive walk over parent/sibling links, reports counts
   in typed entries and checks native products. Home encoding needs only the
   normal writer frames. Released Fixed measure keeps its workspace-free path.
3. Use separate, caller-owned, aligned scratch and output. Preflight selection,
   capabilities, scratch, every destination measure, then output capacity before
   generic emission. Report required scratch through the query. A short
   output reports the measured size. Other failures preserve the result
   and every destination byte. Scratch contents are unspecified after use.
   Never cache a destination plan in the document. Read-only calls with
   disjoint scratch can run concurrently without allocation or mutation.

For example, a BER constructed value containing `04 7D` and 125 payload
bytes has 127 content bytes and occupies 129 bytes with a one-byte tag.
Adding one payload byte makes the child 128 bytes and the parent prefix
grows to three bytes. The new parent occupies 131 bytes. Check both the
two-byte increase and its propagation to any enclosing container.

## Selected wire scope

The proposed additional profile processes the identifier, definite length and
content framing of X.690. LDAP uses definite lengths and supplies a concrete
interop case with nested and empty elements. A small subset exercises two
width transitions and intrinsic classification through all layers. Value
typing and protocol validation remain outside this release.
[ITU-T X.690, clauses 8.1.2–8.1.3](https://www.itu.int/rec/T-REC-X.690/en),
[RFC 4511, sections 4.1.1, 4.3 and 5.1](https://www.rfc-editor.org/rfc/rfc4511.html).

| Part | One supported configuration |
| --- | --- |
| Identifier | All four class bit patterns. Keep the complete encoded identifier, including the constructed bit. Low tag numbers 0–30 use one octet. High form uses one or two base-128 groups for numbers 31–16383, most significant first, with continuation on every nonfinal group. Reject leading zero groups, overlong representations and universal tag number zero (end-of-contents). |
| Length | Value octets only. Lengths 0–127 use short form. Lengths 128–65535 use the shortest definite long form with one or two big-endian length octets. Reject indefinite, reserved, wider and nonminimal forms under this profile. |
| Structure | Bit `0x20` of the first identifier octet selects constructed. Support empty values and containers, concatenated roots, flat read/write, tree read/skip, measured tree write and Document import/edit/measure/encode. No trailer. |

Useful acceptance vectors are a zero-content primitive `42 00`, a private
high-tag primitive `DF 81 00 01 AA` (tag number 128), and the LDAP Unbind
envelope `30 05 02 01 01 42 00`. Its root occupies seven bytes. The two
children start at offsets 2 and 5. For `30 02 04 01` the complete root is
visible and the child crosses its value end at offset 4. For `04 81` the
root length is truncated. Reject `04 81 7F` for a nonminimal length and
`1F 80 1F 00` for a leading zero group. Exercise accepted maxima and the
first excluded widths, including lengths 255/256 and 65535/65536.

As a design check, OpenSSL 4.1.0 `asn1parse -inform DER` read the three
complete literal vectors above from binary input. It reported application
tag 2 with length zero, private tag 128 with length one, and a five-byte
SEQUENCE value with children at offsets 2 and 5. It also read the two
parent-growth examples at 129 and 131 total bytes. These observations check
the examples. Profile-specific rejection and OpenTLV interoperation are
acceptance work for #210 and #211.

The scope excludes indefinite lengths and end markers, scattered or transformed
values, general ASN.1 typing, CER/DER validation, LDAP message validation,
other built-in formats, and the Query, Codec, Schema, Generator and bindings
modules. Trailer handling is tested with a small callback fixture. No shipped
profile or conformance claim depends on that fixture.

## Compatibility, verification and review

Use additive generic C records and entry points for formats, cursors, frames,
diagnostics, source observations and Document options/workspace. Preserve the
released Fixed signatures, record layouts, enum numbers, symbols, package
targets and byte behavior. Keep the concrete Fixed entry points as adapters
to the shared engine, with specialized constant-width operations where
measurement requires them. Existing Fixed callers can keep their initializers
and binaries. To opt in, construct a generic descriptor, select the generic
cursor/options and supply the workspace for the selected operation. Never cast
a released cursor or frame array to a larger generic record.

C++17 exposes the same operations through checked, `noexcept` wrappers.
Format handles and flat readers copy their configuration and borrows. A BER
reader using scan frames requires exclusive use of those frames through reset. Writers
and tree cursors disable copy and move. Document is a move-only owner with
an empty, reusable moved-from state. A fallible factory replaces its output
only on success. A custom policy adapter requires an lvalue at a stable
address. Moving the Document transfers ownership without moving that policy.
Keep Document an opt-in header and preserve static/shared CMake consumers.

| Issue | Implementation decision and acceptance evidence |
| --- | --- |
| [#207](https://github.com/OpenTLV/opentlv/issues/207) Core | Test classification from bare identifiers and reject decode/classification disagreement before publication. Test descriptor combinations, nonprogress, end outside slice, inconsistent spans/counts and forbidden callback statuses. Check uint64 and Win32 boundaries and Fixed vectors in both endiannesses. Measure a Fixed prototype before migrating IO. |
| [#208](https://github.com/OpenTLV/opentlv/issues/208) IO | Relay a measured BEGIN for both release profiles. Use a custom decoder accepting a wider child header than its encoder emits and verify that destination measurement supplies the shorter parent budget. Check unknown-size BEGIN, parent underfill/overfill, retry, skip, empty parent, trailer validation and resume at the next sibling. Assert sentinel output, position and frame preservation on failed events. |
| [#209](https://github.com/OpenTLV/opentlv/issues/209) Document | Create nodes from bare identifiers, reject a conflicting edit without changing the revision, and check source and home extents after a normalizing import. Cover ancestor width transitions in both directions, foreign destination failure on a late sibling, optional source spans, all roots versus a subtree, exact and one-short scratch/output, allocator failure at each request and concurrent read-only operations. Review the shared measured-write plan with #208. |
| [#210](https://github.com/OpenTLV/opentlv/issues/210) Additional format | Implement only the profile above. Test both sides of identifier and length transitions, intrinsic kind conflicts, declared limits and the literal vectors through C99 and C++17. |
| [#211](https://github.com/OpenTLV/opentlv/issues/211) Interoperability | Inventory Corpus cases and Probe/TestLab adapters by revision, profile, limits and supported operation. For Fixed numeric observations map raw identifiers in the configured tag order at the adapter and retain width/leading zeroes. Test asymmetric bytes. Send configuration and input to the adapter, keep independent expected results in the evaluator, and record compared/eligible counts, mismatches, unsupported operations and unavailable infrastructure separately. |
| [#212](https://github.com/OpenTLV/opentlv/issues/212) Release | Run Full CI on the candidate, including x86/x64 layout, immutable released signature/header inventories, static/shared exports, installed C99/C++17 consumers, sanitizer/fuzz, Memcheck and allocation checks. Add a v0.2.0-built shared consumer run against candidate libraries to verify binary compatibility. Review additive exports separately. |

At #207 and on the final candidate use the [pinned flat comparison](performance-baseline.md).
The 56 Callgrind workloads must repeat exactly and may gain zero instructions.
Static/shared Core, IO and linked writers may gain zero measured file or
section bytes. All 3,584 timing workloads must report valid observations.
An additive export can still increase footprint. Record the specific delta
and stop for review if either deterministic budget fails. Preserve the pin
while evaluating it. Compare structural workspace, zero-allocation checks,
Document allocator profiles, instructions and footprint with the
[paired measurements](document-performance.md). Structural and Document timings
have no approved regression threshold.

The maintainer approved the profile, capability dependencies, measured BEGIN,
workspace bounds and additive migration strategy for
[#205](https://github.com/OpenTLV/opentlv/issues/205). The [Core performance
report](format-performance.md) records the prototype review gate.
