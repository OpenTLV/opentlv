#include "structure_model.hpp"

#include <opentlv/io/reader/reader.h>
#include <opentlv/io/reader/tree_reader.h>
#include <opentlv/io/writer/writer.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <iterator>
#include <utility>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;

const opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
const opentlv_classifier_t containers{structure_model::classify_containers, nullptr};
const opentlv_classifier_t primitives{structure_model::classify_primitive, nullptr};

opentlv_result_t classify_constructed(void *, const opentlv_tag_t *, opentlv_kind_t *kind)
{
    *kind = OPENTLV_KIND_CONSTRUCTED;
    return OPENTLV_OK;
}

const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

// Valid streams with empty, nested, sibling and multiple roots, and an opaque payload.
const bytes valid_vectors[] = {
    {},
    {0x20, 0x00},
    {0x20, 0x00, 0x21, 0x00, 0x05, 0x01, 0xEE},
    {0x20, 0x06, 0x21, 0x04, 0x20, 0x02, 0x21, 0x00},
    {0x30, 0x02, 0x20, 0x00, 0x20, 0x04, 0x30, 0x02, 0x21, 0x00},
    {0x20, 0x08, 0x21, 0x02, 0x01, 0x00, 0x21, 0x02, 0x02, 0x00, 0x03, 0x01, 0xCC},
    documented,
};

// Every event from the production cursor and its terminal result and diagnostic.
structure_model::trace read_tree(const bytes &input, const opentlv_fixed_format_t &format,
                                 const opentlv_classifier_t &classifier, size_t capacity,
                                 bool diagnose)
{
    structure_model::trace out;
    // The workspace holds one spare frame that must never be written.
    std::vector<opentlv_frame_t> frames(capacity + 1, opentlv_frame_t{SIZE_MAX, SIZE_MAX});
    opentlv_tree_reader_t reader{};
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&reader, input.data(), input.size(), &format,
                                                   &classifier, frames.data(), capacity));
    for (;;) {
        opentlv_event_t event{};
        out.result =
            diagnose ? opentlv_tree_reader_next_with_diagnostic(&reader, &event, &out.diagnostic)
                     : opentlv_tree_reader_next(&reader, &event);
        if (out.result != OPENTLV_OK) {
            break;
        }
        out.events.push_back(event);
        EXPECT_LE(reader.depth, capacity);
    }
    EXPECT_EQ(SIZE_MAX, frames[capacity].start);
    return out;
}

void expect_same(const structure_model::trace &expected, const structure_model::trace &actual,
                 bool diagnose)
{
    EXPECT_EQ(expected.result, actual.result);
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
    if (diagnose) {
        EXPECT_EQ(expected.diagnostic.result, actual.diagnostic.result);
        EXPECT_EQ(expected.diagnostic.field, actual.diagnostic.field);
        EXPECT_EQ(expected.diagnostic.offset, actual.diagnostic.offset);
        EXPECT_EQ(expected.diagnostic.required, actual.diagnostic.required);
        EXPECT_EQ(expected.diagnostic.available, actual.diagnostic.available);
    }
}

// Every borrowed byte lies inside the input and inside the value of each open parent.
void expect_within_parents(const bytes &input, const structure_model::trace &trace)
{
    const uint8_t *const begin = input.data();
    std::vector<std::pair<const uint8_t *, const uint8_t *>> parents{{begin, begin + input.size()}};
    for (const opentlv_event_t &event : trace.events) {
        const opentlv_element_t &element = event.element;
        const uint8_t *const end = element.value.data + element.value.size;
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            parents.pop_back();
        }
        ASSERT_FALSE(parents.empty());
        EXPECT_GE(element.tag.data, parents.back().first);
        EXPECT_LE(end, parents.back().second);
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            parents.emplace_back(element.value.data, end);
        }
    }
}

void expect_matches_model(const bytes &input, const opentlv_fixed_format_t &format,
                          const opentlv_classifier_t &classifier, size_t capacity)
{
    const auto expected = structure_model::read(input, format, classifier, capacity);
    for (const bool diagnose : {false, true}) {
        SCOPED_TRACE(diagnose);
        const auto actual = read_tree(input, format, classifier, capacity, diagnose);
        expect_same(expected, actual, diagnose);
        expect_within_parents(input, actual);
    }
}

} // namespace

TEST(TreeReaderModel, MatchesTheContractVectorsAtEveryCapacity)
{
    std::vector<bytes> vectors(std::begin(valid_vectors), std::end(valid_vectors));
    vectors.push_back({0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB});
    vectors.push_back({0x20, 0x01, 0x01, 0x00});
    vectors.push_back({0x20, 0x05, 0x01, 0x01, 0xAA});
    for (const bytes &input : vectors) {
        for (size_t capacity = 0; capacity <= 4; ++capacity) {
            SCOPED_TRACE(testing::Message() << input.size() << " bytes, capacity " << capacity);
            expect_matches_model(input, one_byte, containers, capacity);
        }
    }
    const opentlv_fixed_format_t two_byte_tag{{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_classifier_t constructed{classify_constructed, nullptr};
    expect_matches_model({0x20, 0x20, 0x01, 0x01, 0x00}, two_byte_tag, constructed, 2);
}

TEST(TreeReaderModel, MatchesEveryPrefixAndSingleByteCorruption)
{
    // Lengths at and beyond each boundary, and the constructed and primitive tags.
    const uint8_t replacements[] = {0x00, 0x01, 0x02, 0x05, 0x20, 0x21, 0x7F, 0xFF};
    for (const bytes &input : valid_vectors) {
        for (size_t size = 0; size <= input.size(); ++size) {
            SCOPED_TRACE(testing::Message() << "prefix " << size << " of " << input.size());
            // An exact-size copy lets sanitizers detect any read past the supplied input.
            const bytes prefix(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(size));
            expect_matches_model(prefix, one_byte, containers, 3);
        }
        for (size_t index = 0; index < input.size(); ++index) {
            for (const uint8_t replacement : replacements) {
                SCOPED_TRACE(testing::Message() << "byte " << index << " = " << int{replacement});
                bytes corrupted = input;
                corrupted[index] = replacement;
                expect_matches_model(corrupted, one_byte, containers, 3);
            }
        }
    }
}

TEST(TreeReaderModel, AllPrimitiveClassificationMatchesTheFlatReaderForAllLayouts)
{
    for (size_t width = 1; width <= 8; ++width) {
        for (const opentlv_byte_order_t order :
             {OPENTLV_BYTE_ORDER_BIG_ENDIAN, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}) {
            SCOPED_TRACE(width * 10 + static_cast<size_t>(order));
            const opentlv_fixed_format_t format{{2}, {width, order}};
            const uint8_t tags[] = {0x20, 0x01, 0x21, 0x00, 0x30, 0x02};
            const uint8_t payload[] = {0x21, 0x00, 0xAA};
            const opentlv_element_t elements[] = {{{tags, 2}, {payload, 3}},
                                                  {{tags + 2, 2}, {nullptr, 0}},
                                                  {{tags + 4, 2}, {payload, 2}}};
            bytes input(64);
            opentlv_writer_t writer{};
            ASSERT_EQ(OPENTLV_OK,
                      opentlv_writer_init(&writer, input.data(), input.size(), &format));
            for (const opentlv_element_t &element : elements) {
                ASSERT_EQ(OPENTLV_OK, opentlv_writer_write(&writer, &element));
            }
            // Cut the last payload byte so the final record is truncated.
            input.resize(writer.pos - 1);

            const auto tree = read_tree(input, format, primitives, 0, true);
            opentlv_reader_t reader{};
            ASSERT_EQ(OPENTLV_OK,
                      opentlv_reader_init(&reader, input.data(), input.size(), &format));
            opentlv_element_t element{};
            opentlv_diagnostic_t flat{};
            size_t index = 0;
            opentlv_result_t result;
            for (size_t offset = 0;
                 (result = opentlv_reader_next_with_diagnostic(&reader, &element, &flat)) ==
                 OPENTLV_OK;
                 offset = reader.pos) {
                ASSERT_LT(index, tree.events.size());
                const opentlv_event_t &event = tree.events[index++];
                EXPECT_EQ(OPENTLV_EVENT_KIND_ELEMENT, event.kind);
                EXPECT_EQ(0u, event.depth);
                EXPECT_EQ(offset, event.offset);
                EXPECT_EQ(element.tag.data, event.element.tag.data);
                EXPECT_EQ(element.value.data, event.element.value.data);
                EXPECT_EQ(element.value.size, event.element.value.size);
            }
            EXPECT_EQ(2u, index);
            EXPECT_EQ(index, tree.events.size());
            EXPECT_EQ(result, tree.result);
            EXPECT_EQ(flat.result, tree.diagnostic.result);
            EXPECT_EQ(flat.field, tree.diagnostic.field);
            EXPECT_EQ(flat.offset, tree.diagnostic.offset);
            EXPECT_EQ(flat.required, tree.diagnostic.required);
            EXPECT_EQ(flat.available, tree.diagnostic.available);
        }
    }
}

TEST(TreeReaderModel, ReadsNestedStreamsInEveryLayout)
{
    // The documented events at one-byte widths, re-encoded with each layout.
    const auto narrow = structure_model::read(documented, one_byte, containers, 2).events;
    const bytes payload(300, 0x5A);
    auto wide = narrow;
    // Give 01 a payload that needs more than one length byte.
    wide[1].element.value = {payload.data(), payload.size()};
    for (size_t width = 1; width <= 8; ++width) {
        for (const opentlv_byte_order_t order :
             {OPENTLV_BYTE_ORDER_BIG_ENDIAN, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}) {
            SCOPED_TRACE(width * 10 + static_cast<size_t>(order));
            const opentlv_fixed_format_t format{{1}, {width, order}};
            for (const bool large : {false, true}) {
                const auto &sequence = large ? wide : narrow;
                const auto encoded = structure_model::write(sequence, format, containers, 2);
                if (encoded.result != OPENTLV_OK) {
                    // Only the 300-byte payload can exceed a one-byte length field.
                    EXPECT_EQ(1u, width);
                    EXPECT_TRUE(large);
                    continue;
                }
                for (size_t capacity = 0; capacity <= 3; ++capacity) {
                    SCOPED_TRACE(capacity);
                    expect_matches_model(encoded.bytes, format, containers, capacity);
                }
                const auto trace = read_tree(encoded.bytes, format, containers, 2, true);
                ASSERT_EQ(OPENTLV_END, trace.result);
                ASSERT_EQ(6u, trace.events.size());
                EXPECT_EQ(sequence[1].element.value.size, trace.events[1].element.value.size);
            }
        }
    }
}
