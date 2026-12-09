#include "structure_model.hpp"

#include <opentlv/io/reader/reader.h>
#include <opentlv/io/reader/tree_reader.h>
#include <opentlv/io/reader/tree_reader.hpp>
#include <opentlv/io/writer/tree_writer.h>
#include <opentlv/io/writer/tree_writer.hpp>
#include <opentlv/io/writer/writer.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;
using events = std::vector<opentlv_event_t>;

// A tag is constructed when the high bit of its first byte is set.
opentlv_result_t classify_high_bit(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    *kind = (tag->data[0] & 0x80) ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}
const opentlv_classifier_t high_bit{classify_high_bit, nullptr};

// The C cursor's events and terminal result. The workspace has one spare
// frame after the capacity, which the reader must never write.
structure_model::trace read_c(const bytes &input, const opentlv_fixed_format_t &format,
                              size_t capacity)
{
    structure_model::trace out;
    std::vector<opentlv_frame_t> frames(capacity + 1, opentlv_frame_t{SIZE_MAX, SIZE_MAX});
    opentlv_tree_reader_t reader{};
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&reader, input.data(), input.size(), &format,
                                                   &high_bit, frames.data(), capacity));
    opentlv_event_t event{};
    while ((out.result = opentlv_tree_reader_next_with_diagnostic(&reader, &event,
                                                                  &out.diagnostic)) == OPENTLV_OK) {
        out.events.push_back(event);
    }
    EXPECT_EQ(SIZE_MAX, frames[capacity].start);
    EXPECT_EQ(SIZE_MAX, frames[capacity].end);
    return out;
}

structure_model::trace read_cpp(const bytes &input, const opentlv_fixed_format_t &format,
                                size_t capacity)
{
    structure_model::trace out;
    std::vector<opentlv::frame> frames(capacity + 1, opentlv::frame{SIZE_MAX, SIZE_MAX});
    opentlv::tree_reader reader;
    EXPECT_EQ(opentlv::result::ok,
              reader.init(opentlv::from_c(format), {input.data(), input.size()},
                          opentlv::from_c(high_bit), {frames.data(), capacity}));
    opentlv::event event;
    opentlv::diagnostic details;
    opentlv::result result;
    while ((result = reader.next(event, &details)) == opentlv::result::ok) {
        out.events.push_back(opentlv::to_c(event));
    }
    out.result = opentlv::to_c(result);
    out.diagnostic = opentlv::to_c(details);
    EXPECT_EQ(SIZE_MAX, frames[capacity].start);
    return out;
}

// Bytes committed by the C or C++ writer, its result, and the failing event index.
structure_model::encoding write_c(const events &sequence, const opentlv_fixed_format_t &format,
                                  size_t output_size, size_t capacity)
{
    structure_model::encoding out;
    out.bytes.assign(output_size, 0xCD);
    std::vector<opentlv_frame_t> frames(capacity + 1, opentlv_frame_t{SIZE_MAX, SIZE_MAX});
    opentlv_tree_writer_t writer{};
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_writer_init(&writer, out.bytes.data(), out.bytes.size(),
                                                   &format, &high_bit, frames.data(), capacity));
    for (out.failed = 0; out.failed < sequence.size(); ++out.failed) {
        out.result = opentlv_tree_writer_write(&writer, &sequence[out.failed]);
        if (out.result != OPENTLV_OK) {
            break;
        }
    }
    if (out.result == OPENTLV_OK) {
        out.result = opentlv_tree_writer_finish(&writer);
    }
    EXPECT_EQ(SIZE_MAX, frames[capacity].start);
    out.bytes.resize(writer.pos);
    return out;
}

structure_model::encoding write_cpp(const events &sequence, const opentlv_fixed_format_t &format,
                                    size_t output_size, size_t capacity)
{
    structure_model::encoding out;
    out.bytes.assign(output_size, 0xCD);
    std::vector<opentlv::frame> frames(capacity + 1, opentlv::frame{SIZE_MAX, SIZE_MAX});
    opentlv::tree_writer writer;
    EXPECT_EQ(opentlv::result::ok,
              writer.init(opentlv::from_c(format), {out.bytes.data(), out.bytes.size()},
                          opentlv::from_c(high_bit), {frames.data(), capacity}));
    opentlv::result result = opentlv::result::ok;
    for (out.failed = 0; out.failed < sequence.size(); ++out.failed) {
        result = writer.write(opentlv::from_c(sequence[out.failed]));
        if (result != opentlv::result::ok) {
            break;
        }
    }
    if (result == opentlv::result::ok) {
        result = writer.finish();
    }
    out.result = opentlv::to_c(result);
    EXPECT_EQ(SIZE_MAX, frames[capacity].start);
    out.bytes.resize(writer.position());
    return out;
}

void expect_same_trace(const structure_model::trace &expected, const structure_model::trace &actual)
{
    EXPECT_EQ(expected.result, actual.result);
    EXPECT_EQ(expected.diagnostic.result, actual.diagnostic.result);
    EXPECT_EQ(expected.diagnostic.field, actual.diagnostic.field);
    EXPECT_EQ(expected.diagnostic.offset, actual.diagnostic.offset);
    EXPECT_EQ(expected.diagnostic.required, actual.diagnostic.required);
    EXPECT_EQ(expected.diagnostic.available, actual.diagnostic.available);
    ASSERT_EQ(expected.events.size(), actual.events.size());
    for (size_t i = 0; i < expected.events.size(); ++i) {
        SCOPED_TRACE(i);
        const opentlv_event_t &e = expected.events[i];
        const opentlv_event_t &a = actual.events[i];
        EXPECT_EQ(e.kind, a.kind);
        EXPECT_EQ(e.depth, a.depth);
        EXPECT_EQ(e.offset, a.offset);
        EXPECT_EQ(e.element.tag.data, a.element.tag.data);
        EXPECT_EQ(e.element.tag.size, a.element.tag.size);
        EXPECT_EQ(e.element.value.data, a.element.value.data);
        EXPECT_EQ(e.element.value.size, a.element.value.size);
    }
}

// A literal event: tag at `offset`, value of `size` bytes at `value`.
struct expected_event {
    opentlv_event_kind_t kind;
    size_t depth;
    size_t offset;
    size_t value;
    size_t size;
};

struct golden_vector {
    const char *name;
    opentlv_fixed_format_t format;
    bytes wire;
    std::vector<expected_event> events;
    size_t depth;
};

// Independently written nested streams in layouts other than the one-byte contract examples.
const golden_vector golden[] = {
    {"two-byte tag, big-endian two-byte length",
     {{2}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
     {0xC1, 0x01, 0x00, 0x0E,             // container, 14 value bytes
      0x00, 0x05, 0x00, 0x02, 0x41, 0x42, // primitive "AB"
      0xC1, 0x02, 0x00, 0x04,             // container, 4 value bytes
      0x00, 0x06, 0x00, 0x00,             // empty primitive
      0x00, 0x07, 0x00, 0x01, 0x01},      // second root
     {{OPENTLV_EVENT_KIND_BEGIN, 0, 0, 4, 14},
      {OPENTLV_EVENT_KIND_ELEMENT, 1, 4, 8, 2},
      {OPENTLV_EVENT_KIND_BEGIN, 1, 10, 14, 4},
      {OPENTLV_EVENT_KIND_ELEMENT, 2, 14, 18, 0},
      {OPENTLV_EVENT_KIND_END, 1, 10, 14, 4},
      {OPENTLV_EVENT_KIND_END, 0, 0, 4, 14},
      {OPENTLV_EVENT_KIND_ELEMENT, 0, 18, 22, 1}},
     2},
    {"one-byte tag, little-endian four-byte length",
     {{1}, {4, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
     {0xA0, 0x0D, 0x00, 0x00, 0x00,                   // container, 13 value bytes
      0x01, 0x03, 0x00, 0x00, 0x00, 0xAA, 0xBB, 0xCC, // primitive
      0xA1, 0x00, 0x00, 0x00, 0x00},                  // empty container
     {{OPENTLV_EVENT_KIND_BEGIN, 0, 0, 5, 13},
      {OPENTLV_EVENT_KIND_ELEMENT, 1, 5, 10, 3},
      {OPENTLV_EVENT_KIND_BEGIN, 1, 13, 18, 0},
      {OPENTLV_EVENT_KIND_END, 1, 13, 18, 0},
      {OPENTLV_EVENT_KIND_END, 0, 0, 5, 13}},
     2},
    {"three-byte tag, big-endian eight-byte length",
     {{3}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
     {0x80, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0x0C, // container, 12 value bytes
      0x7F, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0x01, // primitive with high tag bytes
      0x5A,                                        // its payload
      0x80, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0, 0},   // empty container root
     {{OPENTLV_EVENT_KIND_BEGIN, 0, 0, 11, 12},
      {OPENTLV_EVENT_KIND_ELEMENT, 1, 11, 22, 1},
      {OPENTLV_EVENT_KIND_END, 0, 0, 11, 12},
      {OPENTLV_EVENT_KIND_BEGIN, 0, 23, 34, 0},
      {OPENTLV_EVENT_KIND_END, 0, 23, 34, 0}},
     1},
};

structure_model::trace expected_trace(const golden_vector &vector)
{
    structure_model::trace out;
    const uint8_t *data = vector.wire.data();
    for (const auto &e : vector.events) {
        out.events.push_back(
            {e.kind,
             e.depth,
             e.offset,
             {{data + e.offset, vector.format.identifier.size}, {data + e.value, e.size}}});
    }
    out.diagnostic = {OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0};
    return out;
}

TEST(StructuralRoundTrip, ReadsAndWritesIndependentGoldenVectorsInCAndCpp)
{
    for (const auto &vector : golden) {
        SCOPED_TRACE(vector.name);
        const auto expected = expected_trace(vector);
        expect_same_trace(expected, read_c(vector.wire, vector.format, vector.depth));
        expect_same_trace(expected, read_cpp(vector.wire, vector.format, vector.depth));
        for (const auto writer : {&write_c, &write_cpp}) {
            const auto encoded =
                writer(expected.events, vector.format, vector.wire.size(), vector.depth);
            EXPECT_EQ(OPENTLV_OK, encoded.result);
            EXPECT_EQ(vector.wire, encoded.bytes);
        }
    }
}

// Deterministic SplitMix64, so every platform generates the same streams.
class sequence_source {
public:
    explicit sequence_source(uint64_t seed) : state_(seed) {}
    uint64_t next()
    {
        uint64_t z = (state_ += UINT64_C(0x9E3779B97F4A7C15));
        z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
        z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
        return z ^ (z >> 31);
    }
    size_t below(size_t bound) { return static_cast<size_t>(next() % bound); }

private:
    uint64_t state_;
};

// A random nested stream described by writer events that borrow stable storage.
struct generated_stream {
    opentlv_fixed_format_t format;
    std::deque<bytes> storage;
    events sequence;
    size_t depth = 0;
    bytes wire;
};

class stream_generator {
public:
    stream_generator(generated_stream &out, uint64_t seed) : out_(out), random_(seed) {}

    void roots(size_t budget)
    {
        while (budget >= header() && random_.below(8) != 0) {
            budget -= element(budget, 0);
        }
    }

private:
    size_t header() const { return out_.format.identifier.size + out_.format.length.size; }

    const uint8_t *tag(bool constructed)
    {
        bytes &tag = out_.storage.emplace_back(out_.format.identifier.size);
        for (auto &byte : tag) {
            byte = static_cast<uint8_t>(random_.next());
        }
        tag[0] = constructed ? (tag[0] | 0x80) : (tag[0] & 0x7F);
        return tag.data();
    }

    // Append one element of at most `budget` bytes and return its size.
    size_t element(size_t budget, size_t depth)
    {
        const size_t limit = static_cast<size_t>(structure_model::length_limit(out_.format.length));
        const size_t room = std::min(budget - header(), limit);
        const size_t tag_size = out_.format.identifier.size;
        if (depth < 6 && random_.below(3) == 0) {
            out_.sequence.push_back({OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{tag(true), tag_size}, {}}});
            out_.depth = std::max(out_.depth, depth + 1);
            size_t used = 0;
            while (room - used >= header() && random_.below(4) != 0) {
                used += element(room - used, depth + 1);
            }
            out_.sequence.push_back({OPENTLV_EVENT_KIND_END, 0, 0, {}});
            return header() + used;
        }
        bytes &value = out_.storage.emplace_back(random_.below(std::min<size_t>(room, 40) + 1));
        for (auto &byte : value) {
            byte = static_cast<uint8_t>(random_.next());
        }
        out_.sequence.push_back({OPENTLV_EVENT_KIND_ELEMENT,
                                 0,
                                 0,
                                 {{tag(false), tag_size}, {value.data(), value.size()}}});
        return header() + value.size();
    }

    generated_stream &out_;
    sequence_source random_;
};

// Streams for every tag width from one to three, all 16 length layouts and four seeds.
std::deque<generated_stream> generated_streams()
{
    std::deque<generated_stream> streams;
    uint64_t seed = 0x131;
    for (size_t tag = 1; tag <= 3; ++tag) {
        for (size_t width = 1; width <= 8; ++width) {
            for (auto order : {OPENTLV_BYTE_ORDER_BIG_ENDIAN, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}) {
                for (int round = 0; round < 4; ++round) {
                    auto &stream = streams.emplace_back();
                    stream.format = {{tag}, {width, order}};
                    stream_generator(stream, ++seed).roots(400);
                    auto encoded = structure_model::write(stream.sequence, stream.format, high_bit,
                                                          stream.depth);
                    EXPECT_EQ(OPENTLV_OK, encoded.result);
                    stream.wire = std::move(encoded.bytes);
                }
            }
        }
    }
    return streams;
}

std::string describe(const generated_stream &stream, size_t index)
{
    return "stream " + std::to_string(index) + ": tag " +
           std::to_string(stream.format.identifier.size) + ", length " +
           std::to_string(stream.format.length.size) +
           (stream.format.length.byte_order == OPENTLV_BYTE_ORDER_BIG_ENDIAN ? " big" : " little") +
           "-endian, " + std::to_string(stream.wire.size()) + " bytes, depth " +
           std::to_string(stream.depth);
}

TEST(StructuralRoundTrip, CrossesCAndCppReadersAndWritersForGeneratedStreams)
{
    const auto streams = generated_streams();
    size_t nested = 0;
    for (size_t i = 0; i < streams.size(); ++i) {
        const auto &stream = streams[i];
        SCOPED_TRACE(describe(stream, i));
        nested += stream.depth > 1;
        const auto model =
            structure_model::read(stream.wire, stream.format, high_bit, stream.depth);
        ASSERT_EQ(OPENTLV_END, model.result);
        ASSERT_EQ(stream.sequence.size(), model.events.size());
        const auto c = read_c(stream.wire, stream.format, stream.depth);
        const auto cpp = read_cpp(stream.wire, stream.format, stream.depth);
        expect_same_trace(model, c);
        expect_same_trace(model, cpp);
        // Each language writes the other's events into an exactly sized buffer.
        for (const auto *source : {&c, &cpp}) {
            for (const auto writer : {&write_c, &write_cpp}) {
                const auto encoded =
                    writer(source->events, stream.format, stream.wire.size(), stream.depth);
                EXPECT_EQ(OPENTLV_OK, encoded.result);
                EXPECT_EQ(stream.wire, encoded.bytes);
            }
        }
    }
    // The generator must exercise siblings below the root, not only flat streams.
    EXPECT_GT(nested, streams.size() / 4);
}

// Committed bytes after the first `count` events, with the length fields of
// elements that are still open cleared. The contract leaves those unspecified.
bytes without_open_lengths(bytes committed, const generated_stream &stream, size_t count)
{
    const size_t tag_size = stream.format.identifier.size;
    const size_t width = stream.format.length.size;
    std::vector<size_t> open;
    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        const opentlv_event_t &event = stream.sequence[i];
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            open.push_back(pos);
            pos += tag_size + width;
        } else if (event.kind == OPENTLV_EVENT_KIND_ELEMENT) {
            pos += tag_size + width + static_cast<size_t>(event.element.value.size);
        } else {
            open.pop_back();
        }
    }
    EXPECT_EQ(pos, committed.size());
    for (const size_t start : open) {
        std::fill_n(committed.begin() + static_cast<std::ptrdiff_t>(start + tag_size), width, 0);
    }
    return committed;
}

TEST(StructuralRoundTrip, OneFrameLessFailsAtTheSameEventInEveryCursor)
{
    const auto streams = generated_streams();
    for (size_t i = 0; i < streams.size(); ++i) {
        const auto &stream = streams[i];
        if (stream.depth == 0) {
            continue;
        }
        SCOPED_TRACE(describe(stream, i));
        const size_t capacity = stream.depth - 1;
        const auto model = structure_model::read(stream.wire, stream.format, high_bit, capacity);
        ASSERT_EQ(OPENTLV_ERR_DEPTH, model.result);
        expect_same_trace(model, read_c(stream.wire, stream.format, capacity));
        expect_same_trace(model, read_cpp(stream.wire, stream.format, capacity));
        const auto reference =
            structure_model::write(stream.sequence, stream.format, high_bit, capacity);
        ASSERT_EQ(OPENTLV_ERR_DEPTH, reference.result);
        for (const auto writer : {&write_c, &write_cpp}) {
            const auto encoded =
                writer(stream.sequence, stream.format, stream.wire.size(), capacity);
            EXPECT_EQ(reference.result, encoded.result);
            EXPECT_EQ(reference.failed, encoded.failed);
            EXPECT_EQ(without_open_lengths(reference.bytes, stream, reference.failed),
                      without_open_lengths(encoded.bytes, stream, reference.failed));
        }
    }
}

TEST(StructuralRoundTrip, MatchesTheReferenceForCorruptLengthsAndTruncations)
{
    const auto streams = generated_streams();
    size_t cases = 0, rejected = 0;
    for (size_t i = 0; i < streams.size(); ++i) {
        const auto &stream = streams[i];
        SCOPED_TRACE(describe(stream, i));
        const auto model =
            structure_model::read(stream.wire, stream.format, high_bit, stream.depth);
        const size_t tag_size = stream.format.identifier.size;
        const auto &length = stream.format.length;
        for (const auto &event : model.events) {
            if (event.kind == OPENTLV_EVENT_KIND_END) {
                continue;
            }
            // Declare one byte more or less than the encoded value.
            for (const int delta : {-1, 1}) {
                if (event.element.value.size == 0 && delta < 0) {
                    continue;
                }
                const uint64_t declared = event.element.value.size + delta;
                if (declared > structure_model::length_limit(length)) {
                    continue;
                }
                bytes corrupt = stream.wire;
                structure_model::encode_length(declared, length,
                                               corrupt.data() + event.offset + tag_size);
                SCOPED_TRACE(testing::Message()
                             << "length at " << event.offset << " " << (delta < 0 ? "-1" : "+1"));
                const auto reference =
                    structure_model::read(corrupt, stream.format, high_bit, stream.depth);
                rejected += reference.result != OPENTLV_END;
                expect_same_trace(reference, read_c(corrupt, stream.format, stream.depth));
                expect_same_trace(reference, read_cpp(corrupt, stream.format, stream.depth));
                ++cases;
            }
            // Cut the input inside the header and just after it.
            for (const size_t cut : {event.offset + 1, event.offset + tag_size + length.size}) {
                const bytes prefix(stream.wire.begin(), stream.wire.begin() + cut);
                SCOPED_TRACE(testing::Message() << "prefix " << cut);
                const auto reference =
                    structure_model::read(prefix, stream.format, high_bit, stream.depth);
                expect_same_trace(reference, read_c(prefix, stream.format, stream.depth));
                ++cases;
            }
        }
    }
    EXPECT_GT(cases, 1000u);
    // Inside a parent, any length change leaves too few or too many bytes.
    EXPECT_GT(rejected, cases / 4);
}

// The children of a value, or the roots of a stream, read as a flat sequence.
void expect_flat_children(const opentlv_fixed_format_t &format, const uint8_t *data, size_t size,
                          const events &sequence, size_t first, size_t depth)
{
    opentlv_reader_t reader{};
    ASSERT_EQ(OPENTLV_OK, opentlv_reader_init(&reader, data, size, &format));
    size_t index = first;
    opentlv_element_t element{};
    opentlv_result_t result;
    while ((result = opentlv_reader_next(&reader, &element)) == OPENTLV_OK) {
        // Skip the descendants of the previous sibling.
        while (index < sequence.size() &&
               (sequence[index].depth != depth || sequence[index].kind == OPENTLV_EVENT_KIND_END)) {
            ++index;
        }
        ASSERT_LT(index, sequence.size());
        const opentlv_event_t &event = sequence[index++];
        EXPECT_EQ(event.element.tag.data, element.tag.data);
        EXPECT_EQ(event.element.value.data, element.value.data);
        EXPECT_EQ(event.element.value.size, element.value.size);
    }
    EXPECT_EQ(OPENTLV_END, result);
    // No sibling remains at this depth before the parent closes.
    for (; index < sequence.size(); ++index) {
        if (sequence[index].depth < depth) {
            break;
        }
        EXPECT_FALSE(sequence[index].depth == depth &&
                     sequence[index].kind != OPENTLV_EVENT_KIND_END);
    }
}

TEST(StructuralInterop, FlatReadersSeeEachConstructedValueAsItsChildren)
{
    const auto streams = generated_streams();
    for (size_t i = 0; i < streams.size(); ++i) {
        const auto &stream = streams[i];
        SCOPED_TRACE(describe(stream, i));
        const auto trace = read_c(stream.wire, stream.format, stream.depth);
        ASSERT_EQ(OPENTLV_END, trace.result);
        expect_flat_children(stream.format, stream.wire.data(), stream.wire.size(), trace.events, 0,
                             0);
        for (size_t e = 0; e < trace.events.size(); ++e) {
            const opentlv_event_t &event = trace.events[e];
            if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
                SCOPED_TRACE(e);
                expect_flat_children(stream.format, event.element.value.data,
                                     static_cast<size_t>(event.element.value.size), trace.events,
                                     e + 1, event.depth + 1);
            }
        }
    }
}

// Encode bottom-up with the flat writer: each END writes its children as one payload.
bytes compose_flat(const opentlv_fixed_format_t &format, const events &sequence)
{
    std::vector<bytes> open(1);
    std::vector<const uint8_t *> tags;
    const auto append = [&format](bytes &into, const opentlv_element_t &element) {
        size_t size = 0;
        EXPECT_EQ(OPENTLV_OK, opentlv_fixed_format_element_size(&format, &element, &size));
        const size_t start = into.size();
        into.resize(start + size);
        size_t written = 0;
        EXPECT_EQ(OPENTLV_OK,
                  opentlv_element_write(into.data() + start, size, &format, &element, &written));
        EXPECT_EQ(size, written);
    };
    for (const auto &event : sequence) {
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            tags.push_back(event.element.tag.data);
            open.emplace_back();
        } else if (event.kind == OPENTLV_EVENT_KIND_ELEMENT) {
            append(open.back(), event.element);
        } else {
            const bytes children = std::move(open.back());
            open.pop_back();
            append(open.back(),
                   {{tags.back(), format.identifier.size}, {children.data(), children.size()}});
            tags.pop_back();
        }
    }
    return open.front();
}

TEST(StructuralInterop, FlatWriterCompositionMatchesTheTreeWriter)
{
    const auto streams = generated_streams();
    for (size_t i = 0; i < streams.size(); ++i) {
        const auto &stream = streams[i];
        SCOPED_TRACE(describe(stream, i));
        EXPECT_EQ(stream.wire, compose_flat(stream.format, stream.sequence));
        const auto encoded =
            write_c(stream.sequence, stream.format, stream.wire.size(), stream.depth);
        EXPECT_EQ(OPENTLV_OK, encoded.result);
        EXPECT_EQ(stream.wire, encoded.bytes);
    }
}

// A chain of nested containers around one primitive, written literally.
bytes chain(size_t depth)
{
    bytes wire;
    for (size_t i = 0; i < depth; ++i) {
        const size_t length = 3 * (depth - 1 - i) + 4;
        wire.insert(wire.end(),
                    {0x80, static_cast<uint8_t>(length >> 8), static_cast<uint8_t>(length)});
    }
    wire.insert(wire.end(), {0x01, 0x00, 0x01, 0x5A});
    return wire;
}

TEST(StructuralLimits, TraversesAndWritesAThousandLevelsWithoutRecursion)
{
    constexpr size_t depth = 1000;
    const opentlv_fixed_format_t format{{1}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const bytes wire = chain(depth);
    const auto c = read_c(wire, format, depth);
    ASSERT_EQ(OPENTLV_END, c.result);
    ASSERT_EQ(2 * depth + 1, c.events.size());
    EXPECT_EQ(OPENTLV_EVENT_KIND_ELEMENT, c.events[depth].kind);
    EXPECT_EQ(depth, c.events[depth].depth);
    EXPECT_EQ(3 * depth, c.events[depth].offset);
    expect_same_trace(c, read_cpp(wire, format, depth));
    for (const auto writer : {&write_c, &write_cpp}) {
        const auto encoded = writer(c.events, format, wire.size(), depth);
        EXPECT_EQ(OPENTLV_OK, encoded.result);
        EXPECT_EQ(wire, encoded.bytes);
    }

    // With one frame less, both cursors stop at the innermost container.
    const auto bounded = read_c(wire, format, depth - 1);
    EXPECT_EQ(OPENTLV_ERR_DEPTH, bounded.result);
    EXPECT_EQ(depth - 1, bounded.events.size());
    for (const auto writer : {&write_c, &write_cpp}) {
        const auto encoded = writer(c.events, format, wire.size(), depth - 1);
        EXPECT_EQ(OPENTLV_ERR_DEPTH, encoded.result);
        EXPECT_EQ(depth - 1, encoded.failed);
        EXPECT_EQ(3 * (depth - 1), encoded.bytes.size());
    }
}

TEST(StructuralLimits, ComparesNestedWireLengthsBeforeNativeConversion)
{
    // An eight-byte length lets a child declare 2^32 or 2^64 - 1 bytes. Both
    // exceed a four-byte size_t on x86 and the parent's extent on every target.
    const opentlv_fixed_format_t format{{1}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    for (const uint64_t declared : {UINT64_C(0x100000000), UINT64_MAX}) {
        SCOPED_TRACE(declared);
        bytes child(9);
        child[0] = 0x01;
        structure_model::encode_length(declared, format.length, child.data() + 1);
        child.push_back(0xEE);
        bytes nested(9);
        nested[0] = 0x80;
        structure_model::encode_length(child.size(), format.length, nested.data() + 1);
        nested.insert(nested.end(), child.begin(), child.end());

        const auto inside = read_c(nested, format, 1);
        ASSERT_EQ(OPENTLV_ERR_NESTING, inside.result);
        ASSERT_EQ(1u, inside.events.size());
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_VALUE, inside.diagnostic.field);
        EXPECT_EQ(18u, inside.diagnostic.offset);
        EXPECT_EQ(declared, inside.diagnostic.required);
        EXPECT_EQ(1u, inside.diagnostic.available);
        expect_same_trace(structure_model::read(nested, format, high_bit, 1), inside);
        expect_same_trace(inside, read_cpp(nested, format, 1));

        const auto root = read_c(child, format, 1);
        EXPECT_EQ(OPENTLV_ERR_TRUNCATED, root.result);
        EXPECT_TRUE(root.events.empty());
        EXPECT_EQ(9u, root.diagnostic.offset);
        EXPECT_EQ(declared, root.diagnostic.required);
        EXPECT_EQ(1u, root.diagnostic.available);
        expect_same_trace(structure_model::read(child, format, high_bit, 1), root);
    }
}

} // namespace
