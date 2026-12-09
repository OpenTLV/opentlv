#include <opentlv/io/reader/tree_reader.h>

#include "expect_view.h"
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

namespace {

using opentlv_test::ExpectView;
using bytes = std::vector<uint8_t>;

constexpr opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
constexpr uint8_t markers[] = {0x99, 0x98, 0x97, 0x96, 0x95};
constexpr opentlv_event_t sentinel{
    OPENTLV_EVENT_KIND_ELEMENT, 77, 78, {{markers, 3}, {markers + 3, 2}}};
constexpr opentlv_frame_t unused_frame{91, 92};

// Calls, the last tag and an optional rejected tag for the documented policy.
struct policy {
    int calls = 0;
    const uint8_t *last = nullptr;
    int reject = -1;
};

opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    auto &state = *static_cast<policy *>(context);
    ++state.calls;
    state.last = tag->data;
    if (tag->data[0] == state.reject) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    const bool constructed = tag->size == 1 && (tag->data[0] == 0x20 || tag->data[0] == 0x21);
    *kind = constructed ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

opentlv_result_t classify_end(void *, const opentlv_tag_t *, opentlv_kind_t *)
{
    return OPENTLV_END;
}

// The documented example: root 20 holds 01 = AA and an empty 21; root 02 is empty.
const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

struct cursor {
    explicit cursor(const bytes &input, size_t capacity = 2,
                    const opentlv_fixed_format_t &format = one_byte)
    {
        frames.fill(unused_frame);
        const opentlv_classifier_t classifier{classify, &state};
        init = opentlv_tree_reader_init(&reader, input.data(), input.size(), &format, &classifier,
                                        frames.data(), capacity);
    }

    policy state;
    std::array<opentlv_frame_t, 4> frames{};
    opentlv_tree_reader_t reader{};
    opentlv_result_t init;
};

void ExpectReader(const opentlv_tree_reader_t &expected, const opentlv_tree_reader_t &actual)
{
    EXPECT_EQ(expected.data, actual.data);
    EXPECT_EQ(expected.size, actual.size);
    EXPECT_EQ(expected.pos, actual.pos);
    EXPECT_EQ(expected.format.identifier.size, actual.format.identifier.size);
    EXPECT_EQ(expected.format.length.size, actual.format.length.size);
    EXPECT_EQ(expected.format.length.byte_order, actual.format.length.byte_order);
    EXPECT_EQ(expected.classifier.classify, actual.classifier.classify);
    EXPECT_EQ(expected.classifier.context, actual.classifier.context);
    EXPECT_EQ(expected.frames, actual.frames);
    EXPECT_EQ(expected.capacity, actual.capacity);
    EXPECT_EQ(expected.depth, actual.depth);
}

void ExpectEvent(const opentlv_event_t &expected, const opentlv_event_t &actual)
{
    EXPECT_EQ(expected.kind, actual.kind);
    EXPECT_EQ(expected.depth, actual.depth);
    EXPECT_EQ(expected.offset, actual.offset);
    ExpectView(expected.element, actual.element);
}

void ExpectDiagnostic(const opentlv_diagnostic_t &expected, const opentlv_diagnostic_t &actual)
{
    EXPECT_EQ(expected.result, actual.result);
    EXPECT_EQ(expected.field, actual.field);
    EXPECT_EQ(expected.offset, actual.offset);
    EXPECT_EQ(expected.required, actual.required);
    EXPECT_EQ(expected.available, actual.available);
}

opentlv_event_t Event(const bytes &input, opentlv_event_kind_t kind, size_t depth, size_t offset,
                      uint64_t value_size)
{
    return {
        kind, depth, offset, {{input.data() + offset, 1}, {input.data() + offset + 2, value_size}}};
}

// A failing call changes no cursor member, frame or event, and a retry repeats it.
void ExpectStopped(cursor &c, opentlv_result_t expected, const opentlv_diagnostic_t &diagnostic)
{
    const opentlv_tree_reader_t before = c.reader;
    const auto frames = c.frames;
    for (int attempt = 0; attempt < 2; ++attempt) {
        opentlv_event_t event = sentinel;
        opentlv_diagnostic_t actual{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, 1, 2, 3};
        ASSERT_EQ(expected, opentlv_tree_reader_next_with_diagnostic(&c.reader, &event, &actual));
        ExpectDiagnostic(diagnostic, actual);
        event = sentinel;
        ASSERT_EQ(expected, opentlv_tree_reader_next(&c.reader, &event));
        ExpectReader(before, c.reader);
        ExpectEvent(sentinel, event);
        for (size_t i = 0; i < frames.size(); ++i) {
            EXPECT_EQ(frames[i].start, c.frames[i].start);
            EXPECT_EQ(frames[i].end, c.frames[i].end);
        }
    }
}

std::vector<opentlv_event_t> ReadAll(cursor &c, opentlv_result_t expected)
{
    std::vector<opentlv_event_t> events;
    opentlv_event_t event{};
    opentlv_result_t result;
    while ((result = opentlv_tree_reader_next(&c.reader, &event)) == OPENTLV_OK) {
        events.push_back(event);
    }
    EXPECT_EQ(expected, result);
    return events;
}

} // namespace

TEST(TreeReaderArguments, InitializationRejectsMissingArgumentsAndPreservesTheCursor)
{
    cursor c(documented);
    ASSERT_EQ(OPENTLV_OK, c.init);
    opentlv_event_t event{};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    const opentlv_tree_reader_t before = c.reader;
    const auto frames = c.frames;

    const uint8_t byte = 0;
    opentlv_frame_t other[1];
    const opentlv_classifier_t valid{classify, &c.state};
    const opentlv_classifier_t no_callback{nullptr, &c.state};
    const opentlv_fixed_format_t zero_tag{{0}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_fixed_format_t unknown_order{{1}, {1, OPENTLV_BYTE_ORDER_UNKNOWN}};
    const opentlv_fixed_format_t wide_header{{SIZE_MAX}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_init(nullptr, &byte, 1, &one_byte, &valid, other, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_init(&c.reader, nullptr, 1, &one_byte, &valid, other, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_init(&c.reader, &byte, 1, nullptr, &valid, other, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_init(&c.reader, &byte, 1, &one_byte, nullptr, other, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_init(&c.reader, &byte, 1, &one_byte, &no_callback, other, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_init(&c.reader, &byte, 1, &one_byte, &valid, nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_tree_reader_init(&c.reader, &byte, 1, &zero_tag, &valid, other, 1));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_tree_reader_init(&c.reader, &byte, 1, &unknown_order, &valid, other, 1));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW,
              opentlv_tree_reader_init(&c.reader, &byte, 1, &wide_header, &valid, other, 1));
    ExpectReader(before, c.reader);
    for (size_t i = 0; i < frames.size(); ++i) {
        EXPECT_EQ(frames[i].start, c.frames[i].start);
        EXPECT_EQ(frames[i].end, c.frames[i].end);
    }
    EXPECT_EQ(1, c.state.calls);
}

TEST(TreeReaderArguments, AcceptsEmptyInputAnEmptyWorkspaceAndItsOwnSnapshots)
{
    policy state;
    const opentlv_classifier_t classifier{classify, &state};
    opentlv_tree_reader_t reader{};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_tree_reader_init(&reader, nullptr, 0, &one_byte, &classifier, nullptr, 0));
    EXPECT_EQ(nullptr, reader.data);
    EXPECT_EQ(nullptr, reader.frames);
    EXPECT_EQ(0u, reader.pos);
    EXPECT_EQ(0u, reader.depth);
    opentlv_event_t event = sentinel;
    opentlv_diagnostic_t diagnostic{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_TAG, 1, 2, 3};
    EXPECT_EQ(OPENTLV_END, opentlv_tree_reader_next_with_diagnostic(&reader, &event, &diagnostic));
    ExpectDiagnostic({OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, diagnostic);
    ExpectEvent(sentinel, event);
    EXPECT_EQ(0, state.calls);

    // Reinitializing from the cursor's own snapshots restarts it on new input.
    opentlv_frame_t frames[1];
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&reader, documented.data(), documented.size(),
                                                   &reader.format, &reader.classifier, frames, 1));
    EXPECT_EQ(&state, reader.classifier.context);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
    ExpectEvent(Event(documented, OPENTLV_EVENT_KIND_BEGIN, 0, 0, 5), event);
    EXPECT_EQ(documented.data(), state.last);
}

TEST(TreeReaderArguments, OperationsRejectMissingArgumentsAndStorage)
{
    cursor c(documented);
    ASSERT_EQ(OPENTLV_OK, c.init);
    opentlv_event_t event = sentinel;
    opentlv_diagnostic_t diagnostic{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_TAG, 1, 2, 3};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_next_with_diagnostic(nullptr, &event, &diagnostic));
    ExpectDiagnostic({OPENTLV_ERR_NULL_ARG, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, diagnostic);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_next(nullptr, &event));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_next(&c.reader, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_skip(nullptr));

    // Initialization never produces these states. They violate the read-only contract.
    opentlv_tree_reader_t broken = c.reader;
    broken.data = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_next(&broken, &event));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_skip(&broken));
    broken = c.reader;
    broken.frames = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_next(&broken, &event));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_reader_skip(&broken));
    broken = c.reader;
    broken.classifier.classify = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_reader_next_with_diagnostic(&broken, &event, &diagnostic));
    ExpectDiagnostic({OPENTLV_ERR_NULL_ARG, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, diagnostic);
    ExpectEvent(sentinel, event);
    EXPECT_EQ(0, c.state.calls);
}

TEST(TreeReaderArguments, RejectsACursorOrFrameBeyondItsBound)
{
    cursor c(documented);
    ASSERT_EQ(OPENTLV_OK, c.init);
    opentlv_event_t event = sentinel;
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    const opentlv_tree_reader_t open = c.reader;

    // Both operations reject the state, and next() also preserves the event.
    const auto expect_invalid = [&](opentlv_tree_reader_t broken) {
        opentlv_event_t out = sentinel;
        opentlv_diagnostic_t diagnostic{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_TAG, 1, 2, 3};
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_tree_reader_next_with_diagnostic(&broken, &out, &diagnostic));
        ExpectDiagnostic({OPENTLV_ERR_INVALID_ARG, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0},
                         diagnostic);
        ExpectEvent(sentinel, out);
        const size_t pos = broken.pos;
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_tree_reader_skip(&broken));
        EXPECT_EQ(pos, broken.pos);
    };
    opentlv_tree_reader_t broken = open;
    broken.depth = 3;
    expect_invalid(broken);
    broken = open;
    broken.depth = 0;
    broken.pos = documented.size() + 1;
    expect_invalid(broken);
    broken = open;
    broken.pos = 8;
    expect_invalid(broken);
    c.frames[0].end = documented.size() + 1;
    expect_invalid(open);

    // A frame without room for a header before its end fails only when it closes.
    const auto expect_invalid_end = [&](opentlv_tree_reader_t broken) {
        opentlv_event_t out = sentinel;
        opentlv_diagnostic_t diagnostic{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_TAG, 1, 2, 3};
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_tree_reader_next_with_diagnostic(&broken, &out, &diagnostic));
        ExpectDiagnostic({OPENTLV_ERR_INVALID_ARG, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0},
                         diagnostic);
        ExpectEvent(sentinel, out);
        EXPECT_EQ(1u, broken.depth);
    };
    broken = open;
    broken.pos = 7;
    c.frames[0] = {6, 7};
    expect_invalid_end(broken);
    c.frames[0] = {0, 1};
    broken.pos = 1;
    expect_invalid_end(broken);
    // A format that no longer validates, at an END and before an element.
    c.frames[0] = {0, 7};
    broken = open;
    broken.format.identifier.size = 0;
    broken.pos = 7;
    expect_invalid_end(broken);
    broken.pos = 2;
    expect_invalid_end(broken);
    EXPECT_EQ(1, c.state.calls);
}

TEST(TreeReaderTraversal, PublishesTheDocumentedEvents)
{
    cursor c(documented);
    ASSERT_EQ(OPENTLV_OK, c.init);
    const opentlv_event_t expected[] = {
        Event(documented, OPENTLV_EVENT_KIND_BEGIN, 0, 0, 5),
        Event(documented, OPENTLV_EVENT_KIND_ELEMENT, 1, 2, 1),
        Event(documented, OPENTLV_EVENT_KIND_BEGIN, 1, 5, 0),
        Event(documented, OPENTLV_EVENT_KIND_END, 1, 5, 0),
        Event(documented, OPENTLV_EVENT_KIND_END, 0, 0, 5),
        Event(documented, OPENTLV_EVENT_KIND_ELEMENT, 0, 7, 0),
    };
    const size_t positions[] = {2, 5, 7, 7, 7, 9};
    const size_t depths[] = {1, 1, 2, 1, 0, 0};
    for (size_t i = 0; i < std::size(expected); ++i) {
        SCOPED_TRACE(i);
        opentlv_event_t event = sentinel;
        opentlv_diagnostic_t diagnostic{OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_TAG, 1, 2, 3};
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_tree_reader_next_with_diagnostic(&c.reader, &event, &diagnostic));
        ExpectEvent(expected[i], event);
        ExpectDiagnostic({OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, diagnostic);
        EXPECT_EQ(positions[i], c.reader.pos);
        EXPECT_EQ(depths[i], c.reader.depth);
    }
    // Two frames hold 20 and then 21. Each element was classified once.
    EXPECT_EQ(0u, c.frames[0].start);
    EXPECT_EQ(7u, c.frames[0].end);
    EXPECT_EQ(5u, c.frames[1].start);
    EXPECT_EQ(7u, c.frames[1].end);
    EXPECT_EQ(4, c.state.calls);
    ExpectStopped(c, OPENTLV_END, {OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0});
    EXPECT_EQ(4, c.state.calls);
}

TEST(TreeReaderTraversal, ACopyContinuesFromTheSameEventOverTheSameInput)
{
    cursor c(documented);
    ASSERT_EQ(OPENTLV_OK, c.init);
    opentlv_event_t first{};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &first));
    // The copy shares the workspace, so it replaces the original from here on.
    opentlv_tree_reader_t copy = c.reader;
    opentlv_event_t event{};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&copy, &event));
    ExpectEvent(Event(documented, OPENTLV_EVENT_KIND_ELEMENT, 1, 2, 1), event);
    EXPECT_EQ(2u, c.reader.pos);
    EXPECT_EQ(5u, copy.pos);
}

TEST(TreeReaderFailures, ReportsTruncatedRootsLikeTheFlatReader)
{
    const struct {
        bytes input;
        size_t events;
        opentlv_diagnostic_t diagnostic;
    } cases[] = {
        {{0x20, 0x05, 0x01, 0x01, 0xAA},
         0,
         {OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 2, 5, 3}},
        {{0x02, 0x00, 0x20}, 1, {OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, 3, 1, 0}},
        {{0x02, 0x00, 0x20, 0x00, 0x01, 0x01},
         3,
         {OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 6, 1, 0}},
    };
    for (const auto &test : cases) {
        SCOPED_TRACE(test.input.size());
        cursor c(test.input);
        ASSERT_EQ(OPENTLV_OK, c.init);
        EXPECT_EQ(test.events, ReadAll(c, OPENTLV_ERR_TRUNCATED).size());
        ExpectStopped(c, OPENTLV_ERR_TRUNCATED, test.diagnostic);
    }
    const opentlv_fixed_format_t two_byte_tag{{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const bytes tag{0x02, 0x02, 0x00, 0x20};
    cursor c(tag, 2, two_byte_tag);
    ASSERT_EQ(OPENTLV_OK, c.init);
    EXPECT_EQ(1u, ReadAll(c, OPENTLV_ERR_TRUNCATED).size());
    ExpectStopped(c, OPENTLV_ERR_TRUNCATED,
                  {OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_TAG, 3, 2, 1});
}

TEST(TreeReaderFailures, ReportsAChildBeyondItsParentAsNesting)
{
    // BB follows the parent and must not complete its child.
    const bytes value{0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB};
    cursor c(value);
    ASSERT_EQ(OPENTLV_OK, c.init);
    const auto events = ReadAll(c, OPENTLV_ERR_NESTING);
    ASSERT_EQ(1u, events.size());
    ExpectEvent(Event(value, OPENTLV_EVENT_KIND_BEGIN, 0, 0, 3), events[0]);
    ExpectStopped(c, OPENTLV_ERR_NESTING,
                  {OPENTLV_ERR_NESTING, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 4, 2, 1});

    // The second child of a nested parent lacks its length field.
    const bytes length{0x20, 0x06, 0x21, 0x03, 0x01, 0x00, 0x02, 0x00};
    cursor nested(length);
    ASSERT_EQ(OPENTLV_OK, nested.init);
    EXPECT_EQ(3u, ReadAll(nested, OPENTLV_ERR_NESTING).size());
    ExpectStopped(nested, OPENTLV_ERR_NESTING,
                  {OPENTLV_ERR_NESTING, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, 7, 1, 0});
    EXPECT_EQ(2u, nested.reader.depth);
}

TEST(TreeReaderFailures, StopsAtTheWorkspaceCapacityAfterClassification)
{
    cursor flat(documented, 0);
    ASSERT_EQ(OPENTLV_OK, flat.init);
    ExpectStopped(flat, OPENTLV_ERR_DEPTH,
                  {OPENTLV_ERR_DEPTH, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0});
    EXPECT_EQ(4, flat.state.calls);

    // The primitive child of the last frame is published, its empty sibling is not.
    cursor one(documented, 1);
    ASSERT_EQ(OPENTLV_OK, one.init);
    EXPECT_EQ(2u, ReadAll(one, OPENTLV_ERR_DEPTH).size());
    ExpectStopped(one, OPENTLV_ERR_DEPTH,
                  {OPENTLV_ERR_DEPTH, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0});
    EXPECT_EQ(5u, one.reader.pos);
    EXPECT_EQ(unused_frame.start, one.frames[1].start);

    // A capacity of zero still traverses a flat stream.
    const bytes primitives{0x01, 0x01, 0xAA, 0x02, 0x00};
    cursor stream(primitives, 0);
    ASSERT_EQ(OPENTLV_OK, stream.init);
    EXPECT_EQ(2u, ReadAll(stream, OPENTLV_END).size());
}

TEST(TreeReaderFailures, ReturnsClassifierErrorsAndRetriesTheClassification)
{
    cursor c(documented);
    ASSERT_EQ(OPENTLV_OK, c.init);
    c.state.reject = 0x21;
    EXPECT_EQ(2u, ReadAll(c, OPENTLV_ERR_INVALID_TAG_SIZE).size());
    const int calls = c.state.calls;
    ExpectStopped(c, OPENTLV_ERR_INVALID_TAG_SIZE,
                  {OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0});
    EXPECT_EQ(calls + 4, c.state.calls);
    EXPECT_EQ(documented.data() + 5, c.state.last);

    // The policy accepts the tag again, so the retry continues.
    c.state.reject = -1;
    EXPECT_EQ(4u, ReadAll(c, OPENTLV_END).size());

    const opentlv_classifier_t ending{classify_end, nullptr};
    opentlv_tree_reader_t reader{};
    opentlv_frame_t frames[1];
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&reader, documented.data(), documented.size(),
                                                   &one_byte, &ending, frames, 1));
    opentlv_event_t event = sentinel;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_tree_reader_next(&reader, &event));
    ExpectEvent(sentinel, event);
    EXPECT_EQ(0u, reader.pos);
}

TEST(TreeReaderFailures, RestartsFromTheFirstByteWithMoreInput)
{
    // Each prefix of the documented stream is a chunk of the same buffer.
    for (size_t size = 0; size < documented.size(); ++size) {
        SCOPED_TRACE(size);
        const bytes prefix(documented.begin(),
                           documented.begin() + static_cast<std::ptrdiff_t>(size));
        cursor c(prefix);
        ASSERT_EQ(OPENTLV_OK, c.init);
        const bool complete = size == 0 || size == 7;
        ReadAll(c, complete ? OPENTLV_END : OPENTLV_ERR_TRUNCATED);
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&c.reader, documented.data(),
                                                       documented.size(), &c.reader.format,
                                                       &c.reader.classifier, c.frames.data(), 2));
        EXPECT_EQ(6u, ReadAll(c, OPENTLV_END).size());
    }
}

TEST(TreeReaderSkip, ClosesTheInnermostElementWithoutReadingItsChildren)
{
    // 20 holds 01 = AA and a malformed 21 whose child exceeds it, then root 02.
    const bytes input{0x20, 0x07, 0x01, 0x01, 0xAA, 0x21, 0x02, 0x30, 0x05, 0x02, 0x00};
    cursor c(input);
    ASSERT_EQ(OPENTLV_OK, c.init);
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_tree_reader_skip(&c.reader));
    EXPECT_EQ(0u, c.reader.pos);

    opentlv_event_t event{};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    ExpectEvent(Event(input, OPENTLV_EVENT_KIND_ELEMENT, 1, 2, 1), event);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    ExpectEvent(Event(input, OPENTLV_EVENT_KIND_BEGIN, 1, 5, 2), event);
    const int calls = c.state.calls;

    // Skipping 21 leaves its malformed child unread. A second skip changes nothing.
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_skip(&c.reader));
    EXPECT_EQ(9u, c.reader.pos);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_skip(&c.reader));
    EXPECT_EQ(2u, c.reader.depth);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    ExpectEvent(Event(input, OPENTLV_EVENT_KIND_END, 1, 5, 2), event);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_skip(&c.reader));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    ExpectEvent(Event(input, OPENTLV_EVENT_KIND_END, 0, 0, 7), event);
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_tree_reader_skip(&c.reader));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c.reader, &event));
    ExpectEvent(Event(input, OPENTLV_EVENT_KIND_ELEMENT, 0, 9, 0), event);
    EXPECT_EQ(calls + 1, c.state.calls);
    ExpectStopped(c, OPENTLV_END, {OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0});

    // Reading through the same element reports its malformed child.
    cursor full(input);
    ASSERT_EQ(OPENTLV_OK, full.init);
    EXPECT_EQ(3u, ReadAll(full, OPENTLV_ERR_NESTING).size());
}
