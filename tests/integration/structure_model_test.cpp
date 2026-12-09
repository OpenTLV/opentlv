#include "structure_model.hpp"

#include <opentlv/io/reader/reader.h>
#include <opentlv/io/writer/writer.h>

#include <gtest/gtest.h>

#include <iterator>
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

// The documented policy, except that tag 21 is rejected.
opentlv_result_t reject_21(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    if (tag->data[0] == 0x21) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    return structure_model::classify_containers(nullptr, tag, kind);
}

// The documented example: root 20 holds 01 = AA and an empty 21; root 02 is empty.
const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

struct expected_event {
    opentlv_event_kind_t kind;
    size_t depth;
    size_t offset;
    size_t value_offset;
    uint64_t value_size;
};

void expect_events(const bytes &input, const std::vector<expected_event> &expected,
                   const std::vector<opentlv_event_t> &actual)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(expected[i].kind, actual[i].kind);
        EXPECT_EQ(expected[i].depth, actual[i].depth);
        EXPECT_EQ(expected[i].offset, actual[i].offset);
        EXPECT_EQ(input.data() + expected[i].offset, actual[i].element.tag.data);
        EXPECT_EQ(1u, actual[i].element.tag.size);
        EXPECT_EQ(input.data() + expected[i].value_offset, actual[i].element.value.data);
        EXPECT_EQ(expected[i].value_size, actual[i].element.value.size);
    }
}

void expect_diagnostic(const opentlv_diagnostic_t &expected, const opentlv_diagnostic_t &actual)
{
    EXPECT_EQ(expected.result, actual.result);
    EXPECT_EQ(expected.field, actual.field);
    EXPECT_EQ(expected.offset, actual.offset);
    EXPECT_EQ(expected.required, actual.required);
    EXPECT_EQ(expected.available, actual.available);
}

// Structural invariants shared by every published sequence.
void expect_balanced(const structure_model::trace &trace)
{
    std::vector<opentlv_event_t> open;
    size_t next_offset = 0;
    for (const opentlv_event_t &event : trace.events) {
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            ASSERT_FALSE(open.empty());
            const opentlv_event_t &begin = open.back();
            EXPECT_EQ(begin.depth, event.depth);
            EXPECT_EQ(begin.offset, event.offset);
            EXPECT_EQ(begin.element.tag.data, event.element.tag.data);
            EXPECT_EQ(begin.element.value.data, event.element.value.data);
            EXPECT_EQ(begin.element.value.size, event.element.value.size);
            open.pop_back();
            continue;
        }
        EXPECT_EQ(open.size(), event.depth);
        // BEGIN and ELEMENT events follow wire order without gaps or overlap.
        EXPECT_EQ(next_offset, event.offset);
        next_offset = static_cast<size_t>(event.element.value.data - event.element.tag.data);
        next_offset += event.offset;
        if (event.kind == OPENTLV_EVENT_KIND_ELEMENT) {
            next_offset += static_cast<size_t>(event.element.value.size);
        } else {
            open.push_back(event);
        }
    }
    if (trace.result == OPENTLV_END) {
        EXPECT_TRUE(open.empty());
    }
}

} // namespace

TEST(StructureModel, PublishesTheDocumentedEvents)
{
    const auto trace = structure_model::read(documented, one_byte, containers, 2);
    ASSERT_EQ(OPENTLV_END, trace.result);
    expect_events(documented,
                  {
                      {OPENTLV_EVENT_KIND_BEGIN, 0, 0, 2, 5},
                      {OPENTLV_EVENT_KIND_ELEMENT, 1, 2, 4, 1},
                      {OPENTLV_EVENT_KIND_BEGIN, 1, 5, 7, 0},
                      {OPENTLV_EVENT_KIND_END, 1, 5, 7, 0},
                      {OPENTLV_EVENT_KIND_END, 0, 0, 2, 5},
                      {OPENTLV_EVENT_KIND_ELEMENT, 0, 7, 9, 0},
                  },
                  trace.events);
    expect_balanced(trace);
}

TEST(StructureModel, PublishesBalancedSequencesForNestedEmptyAndMultipleRoots)
{
    const bytes vectors[] = {
        {},
        {0x20, 0x00},
        {0x20, 0x00, 0x21, 0x00, 0x05, 0x01, 0xEE},
        {0x20, 0x06, 0x21, 0x04, 0x20, 0x02, 0x21, 0x00},
        // A primitive payload that resembles a child stays opaque.
        {0x30, 0x02, 0x20, 0x00, 0x20, 0x04, 0x30, 0x02, 0x21, 0x00},
        documented,
    };
    for (const bytes &input : vectors) {
        SCOPED_TRACE(input.size());
        const auto trace = structure_model::read(input, one_byte, containers, 4);
        EXPECT_EQ(OPENTLV_END, trace.result);
        expect_balanced(trace);
    }
    // Four open elements need four frames. The innermost one is empty.
    const auto deepest = structure_model::read(vectors[3], one_byte, containers, 4);
    ASSERT_EQ(8u, deepest.events.size());
    EXPECT_EQ(OPENTLV_EVENT_KIND_BEGIN, deepest.events[3].kind);
    EXPECT_EQ(3u, deepest.events[3].depth);
    EXPECT_EQ(0u, deepest.events[3].element.value.size);
    EXPECT_EQ(OPENTLV_ERR_DEPTH, structure_model::read(vectors[3], one_byte, containers, 3).result);
}

TEST(StructureModel, TheWorkspaceCapacityLimitsOpenElements)
{
    // Capacity 0 traverses flat streams but rejects the first BEGIN.
    auto trace = structure_model::read(documented, one_byte, containers, 0);
    EXPECT_EQ(OPENTLV_ERR_DEPTH, trace.result);
    EXPECT_TRUE(trace.events.empty());
    expect_diagnostic({OPENTLV_ERR_DEPTH, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0},
                      trace.diagnostic);

    // A primitive child may sit one level below the last frame.
    trace = structure_model::read(documented, one_byte, containers, 1);
    EXPECT_EQ(OPENTLV_ERR_DEPTH, trace.result);
    expect_events(
        documented,
        {{OPENTLV_EVENT_KIND_BEGIN, 0, 0, 2, 5}, {OPENTLV_EVENT_KIND_ELEMENT, 1, 2, 4, 1}},
        trace.events);

    trace = structure_model::read(documented, one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_END, trace.result);
    EXPECT_EQ(6u, trace.events.size());
}

TEST(StructureModel, AChildBeyondItsParentIsMalformedNotTruncated)
{
    // Parent 20 declares three bytes, its child declares two payload bytes after
    // a two-byte header. BB lies outside the parent and is never borrowed.
    const bytes value_overrun{0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB};
    auto trace = structure_model::read(value_overrun, one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_ERR_NESTING, trace.result);
    expect_events(value_overrun, {{OPENTLV_EVENT_KIND_BEGIN, 0, 0, 2, 3}}, trace.events);
    expect_diagnostic({OPENTLV_ERR_NESTING, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 4, 2, 1},
                      trace.diagnostic);

    const bytes length_overrun{0x20, 0x01, 0x01, 0x00};
    trace = structure_model::read(length_overrun, one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_ERR_NESTING, trace.result);
    expect_diagnostic({OPENTLV_ERR_NESTING, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, 3, 1, 0},
                      trace.diagnostic);

    const opentlv_fixed_format_t two_byte_tag{{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const bytes tag_overrun{0x20, 0x20, 0x01, 0x01, 0x00};
    const opentlv_classifier_t everything_constructed{classify_constructed, nullptr};
    trace = structure_model::read(tag_overrun, two_byte_tag, everything_constructed, 2);
    EXPECT_EQ(OPENTLV_ERR_NESTING, trace.result);
    expect_diagnostic({OPENTLV_ERR_NESTING, OPENTLV_DIAGNOSTIC_FIELD_TAG, 3, 2, 1},
                      trace.diagnostic);
}

TEST(StructureModel, AnIncompleteRootIsTruncatedLikeAFlatRead)
{
    // The whole value of a constructed root must be present before its BEGIN.
    const bytes input{0x20, 0x05, 0x01, 0x01, 0xAA};
    const auto trace = structure_model::read(input, one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, trace.result);
    EXPECT_TRUE(trace.events.empty());

    opentlv_element_t element{};
    size_t consumed = 0;
    opentlv_diagnostic_t flat{};
    ASSERT_EQ(OPENTLV_ERR_TRUNCATED,
              opentlv_element_read_with_diagnostic(input.data(), input.size(), &one_byte, &element,
                                                   &consumed, &flat));
    expect_diagnostic(flat, trace.diagnostic);
    expect_diagnostic({OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 2, 5, 3},
                      trace.diagnostic);
}

TEST(StructureModel, AllPrimitiveClassificationMatchesTheFlatReader)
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

            const auto trace = structure_model::read(input, format, primitives, 0);
            opentlv_reader_t reader{};
            ASSERT_EQ(OPENTLV_OK,
                      opentlv_reader_init(&reader, input.data(), input.size(), &format));
            opentlv_element_t element{};
            opentlv_diagnostic_t flat{};
            size_t index = 0;
            for (;;) {
                const size_t offset = reader.pos;
                const opentlv_result_t result =
                    opentlv_reader_next_with_diagnostic(&reader, &element, &flat);
                if (result != OPENTLV_OK) {
                    EXPECT_EQ(result, trace.result);
                    expect_diagnostic(flat, trace.diagnostic);
                    break;
                }
                ASSERT_LT(index, trace.events.size());
                const opentlv_event_t &event = trace.events[index++];
                EXPECT_EQ(OPENTLV_EVENT_KIND_ELEMENT, event.kind);
                EXPECT_EQ(0u, event.depth);
                EXPECT_EQ(offset, event.offset);
                EXPECT_EQ(element.tag.data, event.element.tag.data);
                EXPECT_EQ(element.value.data, event.element.value.data);
                EXPECT_EQ(element.value.size, event.element.value.size);
            }
            EXPECT_EQ(2u, index);
            EXPECT_EQ(index, trace.events.size());
            EXPECT_EQ(OPENTLV_ERR_TRUNCATED, trace.result);
        }
    }
}

TEST(StructureModel, ClassifierErrorsStopTraversalAndWriting)
{
    const opentlv_classifier_t rejecting{reject_21, nullptr};
    const auto trace = structure_model::read(documented, one_byte, rejecting, 2);
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE, trace.result);
    EXPECT_EQ(2u, trace.events.size());
    expect_diagnostic({OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0},
                      trace.diagnostic);

    const auto events = structure_model::read(documented, one_byte, containers, 2).events;
    const auto encoded = structure_model::write(events, one_byte, rejecting, 2);
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE, encoded.result);
    EXPECT_EQ(2u, encoded.failed);
    // The length of the open element 20 is not final, so only its tag and child are compared.
    ASSERT_EQ(5u, encoded.bytes.size());
    EXPECT_EQ(0x20, encoded.bytes[0]);
    EXPECT_EQ(bytes(documented.begin() + 2, documented.begin() + 5),
              bytes(encoded.bytes.begin() + 2, encoded.bytes.end()));
}

TEST(StructureModel, WritingReaderEventsReproducesTheInput)
{
    const bytes vectors[] = {
        {},
        {0x20, 0x00},
        {0x20, 0x06, 0x21, 0x04, 0x20, 0x02, 0x21, 0x00},
        {0x30, 0x02, 0x20, 0x00, 0x20, 0x04, 0x30, 0x02, 0x21, 0x00},
        documented,
    };
    for (const bytes &input : vectors) {
        SCOPED_TRACE(input.size());
        auto events = structure_model::read(input, one_byte, containers, 4).events;
        auto encoded = structure_model::write(events, one_byte, containers, 4);
        ASSERT_EQ(OPENTLV_OK, encoded.result);
        EXPECT_EQ(input, encoded.bytes);

        // Reader-only members are ignored, so stale values change nothing.
        for (opentlv_event_t &event : events) {
            event.depth += 7;
            event.offset += 11;
            if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
                event.element.value = {nullptr, 0};
            } else if (event.kind == OPENTLV_EVENT_KIND_END) {
                event.element = {};
            }
        }
        encoded = structure_model::write(events, one_byte, containers, 4);
        ASSERT_EQ(OPENTLV_OK, encoded.result);
        EXPECT_EQ(input, encoded.bytes);
    }
}

TEST(StructureModel, WritingRejectsInvalidSequencesAndKeepsCommittedBytes)
{
    const uint8_t tags[] = {0x20, 0x01, 0x20, 0x20};
    const opentlv_element_t container{{tags, 1}, {nullptr, 0}};
    const opentlv_element_t primitive{{tags + 1, 1}, {nullptr, 0}};
    const opentlv_element_t wide{{tags + 2, 2}, {nullptr, 0}};
    const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, container};
    const opentlv_event_t child{OPENTLV_EVENT_KIND_ELEMENT, 1, 2, primitive};
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    const struct {
        std::vector<opentlv_event_t> events;
        opentlv_result_t result;
        size_t failed;
        bytes committed;
    } cases[] = {
        {{end}, OPENTLV_ERR_INVALID_ARG, 0, {}},
        {{begin, end, end}, OPENTLV_ERR_INVALID_ARG, 2, {0x20, 0x00}},
        {{{static_cast<opentlv_event_kind_t>(0), 0, 0, primitive}}, OPENTLV_ERR_INVALID_ARG, 0, {}},
        {{{OPENTLV_EVENT_KIND_BEGIN, 0, 0, primitive}}, OPENTLV_ERR_INVALID_ARG, 0, {}},
        {{begin, {OPENTLV_EVENT_KIND_ELEMENT, 1, 2, container}},
         OPENTLV_ERR_INVALID_ARG,
         1,
         {0x20, 0x00}},
        {{{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, wide}}, OPENTLV_ERR_INVALID_TAG_SIZE, 0, {}},
        {{begin, begin, begin}, OPENTLV_ERR_DEPTH, 2, {0x20, 0x00, 0x20, 0x00}},
        // Finalization fails while an element is open.
        {{begin, child}, OPENTLV_ERR_INVALID_ARG, 2, {0x20, 0x00, 0x01, 0x00}},
    };
    for (size_t i = 0; i < std::size(cases); ++i) {
        SCOPED_TRACE(i);
        const auto encoded = structure_model::write(cases[i].events, one_byte, containers, 2);
        EXPECT_EQ(cases[i].result, encoded.result);
        EXPECT_EQ(cases[i].failed, encoded.failed);
        EXPECT_EQ(cases[i].committed, encoded.bytes);
    }
}

TEST(StructureModel, WritingRejectsTheEventThatOverflowsTheOutermostLength)
{
    const uint8_t tags[] = {0x20, 0x21, 0x01};
    const bytes payload(255, 0xAB);
    const auto event = [&](opentlv_event_kind_t kind, const uint8_t *tag, size_t size) {
        return opentlv_event_t{kind, 0, 0, {{tag, 1}, {payload.data(), size}}};
    };
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};

    // 20 holds 21, whose 252-byte child fits 21 (254) but not 20 (256).
    auto encoded = structure_model::write({event(OPENTLV_EVENT_KIND_BEGIN, tags, 0),
                                           event(OPENTLV_EVENT_KIND_BEGIN, tags + 1, 0),
                                           event(OPENTLV_EVENT_KIND_ELEMENT, tags + 2, 252)},
                                          one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, encoded.result);
    EXPECT_EQ(2u, encoded.failed);
    EXPECT_EQ(4u, encoded.bytes.size());

    // At exactly 255 bytes every open element can still close.
    encoded = structure_model::write({event(OPENTLV_EVENT_KIND_BEGIN, tags, 0),
                                      event(OPENTLV_EVENT_KIND_BEGIN, tags + 1, 0),
                                      event(OPENTLV_EVENT_KIND_ELEMENT, tags + 2, 251), end, end},
                                     one_byte, containers, 2);
    ASSERT_EQ(OPENTLV_OK, encoded.result);
    ASSERT_EQ(257u, encoded.bytes.size());
    EXPECT_EQ(0xFF, encoded.bytes[1]);
    EXPECT_EQ(0xFD, encoded.bytes[3]);
    const auto trace = structure_model::read(encoded.bytes, one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_END, trace.result);
    EXPECT_EQ(5u, trace.events.size());

    // A primitive longer than its own length field is rejected first.
    encoded = structure_model::write(
        {event(OPENTLV_EVENT_KIND_ELEMENT, tags + 2, 255),
         {OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{tags + 2, 1}, {payload.data(), 256}}}},
        one_byte, containers, 2);
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, encoded.result);
    EXPECT_EQ(1u, encoded.failed);
    EXPECT_EQ(257u, encoded.bytes.size());
}
