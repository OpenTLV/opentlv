#include <opentlv/io/writer/tree_writer.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;

constexpr opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
constexpr uint8_t container = 0x20, primitive = 0x01, payload = 0xAB;
// depth, offset, the BEGIN value and the END element carry only reader information.
constexpr opentlv_event_t begin{
    OPENTLV_EVENT_KIND_BEGIN, 99, 88, {{&container, 1}, {nullptr, UINT64_MAX}}};
constexpr opentlv_event_t child{
    OPENTLV_EVENT_KIND_ELEMENT, 99, 88, {{&primitive, 1}, {&payload, 1}}};
constexpr opentlv_event_t end{
    OPENTLV_EVENT_KIND_END, 99, 88, {{nullptr, SIZE_MAX}, {nullptr, UINT64_MAX}}};
constexpr opentlv_frame_t unused{789, 456};
constexpr opentlv_diagnostic_t stale{OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_TAG, 44, 55, 66};

struct policy {
    size_t calls = 0;
    opentlv_result_t result = OPENTLV_OK;
};

opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    auto &state = *static_cast<policy *>(context);
    ++state.calls;
    *kind = tag->data[0] == container ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return state.result;
}

struct cursor {
    explicit cursor(size_t capacity = 32, size_t frame_capacity = 2,
                    const opentlv_fixed_format_t &format = one_byte)
        : output(capacity + 2, 0xCD), frames(frame_capacity + 1, unused)
    {
        const opentlv_classifier_t classifier{classify, &state};
        EXPECT_EQ(OPENTLV_OK,
                  opentlv_tree_writer_init(&writer, output.data() + 1, capacity, &format,
                                           &classifier, frames.data(), frame_capacity));
    }

    bytes output;
    std::vector<opentlv_frame_t> frames;
    policy state;
    opentlv_tree_writer_t writer{};
};

void ExpectState(const opentlv_tree_writer_t &expected, const opentlv_tree_writer_t &actual)
{
    EXPECT_EQ(expected.data, actual.data);
    EXPECT_EQ(expected.capacity, actual.capacity);
    EXPECT_EQ(expected.pos, actual.pos);
    EXPECT_EQ(expected.format.identifier.size, actual.format.identifier.size);
    EXPECT_EQ(expected.format.length.size, actual.format.length.size);
    EXPECT_EQ(expected.format.length.byte_order, actual.format.length.byte_order);
    EXPECT_EQ(expected.classifier.classify, actual.classifier.classify);
    EXPECT_EQ(expected.classifier.context, actual.classifier.context);
    EXPECT_EQ(expected.frames, actual.frames);
    EXPECT_EQ(expected.frame_capacity, actual.frame_capacity);
    EXPECT_EQ(expected.depth, actual.depth);
}

void ExpectDiagnostic(const opentlv_diagnostic_t &expected, const opentlv_diagnostic_t &actual)
{
    EXPECT_EQ(expected.result, actual.result);
    EXPECT_EQ(expected.field, actual.field);
    EXPECT_EQ(expected.offset, actual.offset);
    EXPECT_EQ(expected.required, actual.required);
    EXPECT_EQ(expected.available, actual.available);
}

void ExpectFrames(const std::vector<opentlv_frame_t> &expected,
                  const std::vector<opentlv_frame_t> &actual)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(expected[i].start, actual[i].start);
        EXPECT_EQ(expected[i].end, actual[i].end);
    }
}

void ExpectRejected(cursor &c, const opentlv_event_t &event, opentlv_result_t error,
                    opentlv_diagnostic_field_t field = OPENTLV_DIAGNOSTIC_FIELD_NONE,
                    size_t offset = 0, size_t required = 0, size_t available = 0)
{
    const auto writer = c.writer;
    const auto frames = c.frames;
    const auto output = c.output;
    opentlv_diagnostic_t diagnostic = stale;
    EXPECT_EQ(error, opentlv_tree_writer_write_with_diagnostic(&c.writer, &event, &diagnostic));
    ExpectDiagnostic({error, field, offset, required, available}, diagnostic);
    EXPECT_EQ(error, opentlv_tree_writer_write(&c.writer, &event));
    ExpectState(writer, c.writer);
    ExpectFrames(frames, c.frames);
    EXPECT_EQ(output, c.output);
}

TEST(TreeWriterArguments, InitializationPreservesStateOnFailure)
{
    cursor c;
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    const auto before = c.writer;
    const auto output = c.output;
    const auto frames = c.frames;
    const opentlv_classifier_t classifier{classify, &c.state};
    const opentlv_classifier_t missing{nullptr, nullptr};
    const opentlv_fixed_format_t invalid{{0}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_fixed_format_t overflowing{{SIZE_MAX}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_writer_init(nullptr, nullptr, 0, &one_byte, &classifier, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_writer_init(&c.writer, nullptr, 1, &one_byte, &classifier, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_writer_init(&c.writer, nullptr, 0, nullptr, &classifier, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_writer_init(&c.writer, nullptr, 0, &one_byte, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_writer_init(&c.writer, nullptr, 0, &one_byte, &missing, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_tree_writer_init(&c.writer, nullptr, 0, &one_byte, &classifier, nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_tree_writer_init(&c.writer, nullptr, 0, &invalid, &classifier, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_tree_writer_init(&c.writer, nullptr, 0, &overflowing,
                                                             &classifier, nullptr, 0));
    ExpectState(before, c.writer);
    ExpectFrames(frames, c.frames);
    EXPECT_EQ(output, c.output);
    EXPECT_EQ(1u, c.state.calls);

    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_init(&c.writer, nullptr, 0, &c.writer.format,
                                                   &c.writer.classifier, nullptr, 0));
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    ExpectRejected(c, child, OPENTLV_ERR_BUFFER_TOO_SHORT, OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, 0, 3,
                   0);
    ExpectRejected(c, begin, OPENTLV_ERR_DEPTH);
}

TEST(TreeWriterEncoding, EncodesNestedAndEmptyElementsAtExactCapacity)
{
    // Root 01 = AB, then 20 containing an empty 20 and a primitive 01 = AB.
    const bytes expected{0xCD, 0x01, 0x01, 0xAB, 0x20, 0x05, 0x20, 0x00, 0x01, 0x01, 0xAB, 0xCD};
    cursor c(expected.size() - 2);
    for (const auto &event : {child, begin, begin, end, child, end}) {
        opentlv_diagnostic_t diagnostic = stale;
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_tree_writer_write_with_diagnostic(&c.writer, &event, &diagnostic));
        ExpectDiagnostic({OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, diagnostic);
    }
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    EXPECT_EQ(expected.size() - 2, c.writer.pos);
    EXPECT_EQ(expected, c.output);
    EXPECT_EQ(4u, c.state.calls);
    EXPECT_EQ(unused.start, c.frames.back().start);
    EXPECT_EQ(unused.end, c.frames.back().end);
}

TEST(TreeWriterEncoding, FinalizationChecksBalanceAndAllowsAnotherRoot)
{
    cursor c(7);
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    const auto writer = c.writer;
    const auto frames = c.frames;
    const auto output = c.output;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_tree_writer_finish(&c.writer));
    ExpectState(writer, c.writer);
    ExpectFrames(frames, c.frames);
    EXPECT_EQ(output, c.output);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &child));
    EXPECT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    EXPECT_EQ((bytes{0xCD, 0x20, 0x02, 0x20, 0, 1, 1, 0xAB, 0xCD}), c.output);
}

TEST(TreeWriterCapacity, ReportsTheFirstEventThatDoesNotFit)
{
    // With four output bytes, the primitive child is one byte short.
    cursor c(4, 1);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    ExpectRejected(c, child, OPENTLV_ERR_BUFFER_TOO_SHORT, OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, 2, 3,
                   2);
    auto empty = child;
    empty.element.value = {nullptr, 0};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &empty));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    EXPECT_EQ((bytes{0xCD, 0x20, 0x02, 1, 0, 0xCD}), c.output);
    cursor short_header(1);
    ExpectRejected(short_header, begin, OPENTLV_ERR_BUFFER_TOO_SHORT,
                   OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, 0, 2, 1);
}

TEST(TreeWriterFailures, ChecksEventAndElementBeforeClassificationAndDepthBeforeCapacity)
{
    cursor c(2, 1);
    ExpectRejected(c, end, OPENTLV_ERR_INVALID_ARG);
    ExpectRejected(c, {}, OPENTLV_ERR_INVALID_ARG);
    auto invalid = child;
    invalid.element.tag.data = nullptr;
    ExpectRejected(c, invalid, OPENTLV_ERR_NULL_ARG);
    invalid.element.tag = {&primitive, 0};
    ExpectRejected(c, invalid, OPENTLV_ERR_INVALID_TAG_SIZE);
    invalid = child;
    invalid.element.value.data = nullptr;
    ExpectRejected(c, invalid, OPENTLV_ERR_NULL_ARG);
    invalid.element.value = {&payload, 256};
    ExpectRejected(c, invalid, OPENTLV_ERR_INVALID_LENGTH);
    EXPECT_EQ(0u, c.state.calls);
    invalid = child;
    invalid.kind = OPENTLV_EVENT_KIND_BEGIN;
    ExpectRejected(c, invalid, OPENTLV_ERR_INVALID_ARG);
    invalid = child;
    invalid.element.tag = {&container, 1};
    ExpectRejected(c, invalid, OPENTLV_ERR_INVALID_ARG);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    c.state.result = OPENTLV_ERR_BUFFER_TOO_SHORT;
    ExpectRejected(c, begin, OPENTLV_ERR_BUFFER_TOO_SHORT);
    c.state.result = OPENTLV_END;
    ExpectRejected(c, child, OPENTLV_ERR_INVALID_ARG);
    c.state.result = OPENTLV_OK;
    ExpectRejected(c, begin, OPENTLV_ERR_DEPTH);
    EXPECT_EQ(11u, c.state.calls);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    EXPECT_EQ(11u, c.state.calls);
}

TEST(TreeWriterCapacity, RejectsTheEventThatWouldOverflowAnAncestor)
{
    // The primitive root before both containers makes the outer frame start nonzero.
    cursor c(260);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &child));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    const bytes value(252, 0x5A);
    auto leaf = child;
    leaf.element.value = {value.data(), value.size()};
    // 252+2 fits the inner element. 252+2+2 exceeds the outer limit by one.
    ExpectRejected(c, leaf, OPENTLV_ERR_INVALID_LENGTH);
    --leaf.element.value.size;
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &leaf));
    // Even an empty container's header now overflows the outer length.
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    ExpectRejected(c, begin, OPENTLV_ERR_INVALID_LENGTH);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&c.writer));
    EXPECT_EQ(260u, c.writer.pos);
    bytes expected(c.output.size(), 0x5A);
    const bytes headers{0xCD, 1, 1, 0xAB, 0x20, 0xFF, 0x20, 0xFD, 1, 0xFB};
    std::copy(headers.begin(), headers.end(), expected.begin());
    expected.back() = 0xCD;
    EXPECT_EQ(expected, c.output);
}

TEST(TreeWriterFailures, RejectsOverflowBeforeReadingPayloadOrClassifying)
{
    const opentlv_fixed_format_t wide{{1}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    cursor c(16, 1, wide);
    auto huge = child;
    huge.element.value.size = SIZE_MAX;
    ExpectRejected(c, huge, OPENTLV_ERR_OVERFLOW);
#if SIZE_MAX < UINT64_MAX
    huge.element.value.size = static_cast<uint64_t>(SIZE_MAX) + 1;
    ExpectRejected(c, huge, OPENTLV_ERR_NATIVE_SIZE);
#endif
    EXPECT_EQ(0u, c.state.calls);
}

TEST(TreeWriterFailures, ChecksCursorBoundsBeforeAccessingOutputOrFrames)
{
    cursor c;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_writer_finish(nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_writer_write(nullptr, &child));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_tree_writer_write(&c.writer, nullptr));
    const auto initialized = c.writer;
    c.writer.data = nullptr;
    ExpectRejected(c, child, OPENTLV_ERR_NULL_ARG);
    c.writer = initialized;
    c.writer.frames = nullptr;
    ExpectRejected(c, child, OPENTLV_ERR_NULL_ARG);
    c.writer = initialized;
    c.writer.pos = c.writer.capacity + 1;
    ExpectRejected(c, child, OPENTLV_ERR_INVALID_ARG);
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_tree_writer_finish(&c.writer));
    c.writer = initialized;
    c.writer.depth = c.writer.frame_capacity + 1;
    ExpectRejected(c, end, OPENTLV_ERR_INVALID_ARG);
    EXPECT_EQ(0u, c.state.calls);
}

TEST(TreeWriterFailures, ChecksAnOpenFrameBeforeCalculatingOrPatchingItsLength)
{
    // These intentionally damaged cursor states cannot arise from successful appends.
    cursor c(258);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    c.frames[0].start = c.writer.pos + 1;
    ExpectRejected(c, child, OPENTLV_ERR_INVALID_ARG);
    c.frames[0].start = c.writer.pos;
    ExpectRejected(c, end, OPENTLV_ERR_INVALID_ARG);
    c.frames[0].start = 0;
    c.writer.format.length.size = 0;
    ExpectRejected(c, end, OPENTLV_ERR_INVALID_ARG);
    c.writer.format = one_byte;
    c.writer.pos = c.writer.capacity;
    ExpectRejected(c, end, OPENTLV_ERR_INVALID_LENGTH);
}

TEST(TreeWriterCapacity, CountsTheChildHeaderWhenBoundingAnEmptyParent)
{
    cursor c(258);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    const bytes value(254, 0xA1);
    auto large = child;
    large.element.value = {value.data(), value.size()};
    ExpectRejected(c, large, OPENTLV_ERR_INVALID_LENGTH);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    EXPECT_EQ(2u, c.writer.pos);
    EXPECT_EQ(0u, c.writer.data[1]);
}

TEST(TreeWriterEncoding, CopiesTagAndPayloadFromAnEarlierDisjointPrefix)
{
    cursor c(8);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &child));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &begin));
    auto copy = child;
    copy.element = {{c.writer.data, 1}, {c.writer.data + 2, 1}};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &copy));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&c.writer, &end));
    EXPECT_EQ((bytes{0xCD, 1, 1, 0xAB, 0x20, 3, 1, 1, 0xAB, 0xCD}), c.output);
}

} // namespace
