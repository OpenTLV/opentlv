#include "structure_model.hpp"

#include <opentlv/io/reader/tree_reader.h>
#include <opentlv/io/writer/tree_writer.h>

#include <gtest/gtest.h>

#include <array>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;

constexpr opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
const opentlv_classifier_t containers{structure_model::classify_containers, nullptr};

TEST(TreeWriterModel, WritingReaderEventsReproducesIndependentWireVectors)
{
    const bytes vectors[] = {
        {},
        {0x20, 0x00},
        {0x20, 0x00, 0x21, 0x00, 0x05, 0x01, 0xEE},
        {0x20, 0x06, 0x21, 0x04, 0x20, 0x02, 0x21, 0x00},
        {0x30, 0x02, 0x20, 0x00, 0x20, 0x04, 0x30, 0x02, 0x21, 0x00},
        {0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00},
    };
    for (const auto &wire : vectors) {
        SCOPED_TRACE(wire.size());
        std::array<opentlv_frame_t, 4> read_frames{}, write_frames{};
        opentlv_tree_reader_t reader{};
        opentlv_tree_writer_t writer{};
        bytes output(wire.size(), 0xCD);
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_tree_reader_init(&reader, wire.data(), wire.size(), &one_byte,
                                           &containers, read_frames.data(), read_frames.size()));
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_tree_writer_init(&writer, output.data(), output.size(), &one_byte,
                                           &containers, write_frames.data(), write_frames.size()));
        opentlv_event_t event{};
        opentlv_result_t result;
        while ((result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK) {
            ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_write(&writer, &event));
        }
        EXPECT_EQ(OPENTLV_END, result);
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&writer));
        EXPECT_EQ(wire.size(), writer.pos);
        EXPECT_EQ(wire, output);
    }
}

// Two-byte tags beginning with 00 are primitive; all others are constructed.
opentlv_result_t classify_wide(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    *kind = tag->data[0] == 0 ? OPENTLV_KIND_PRIMITIVE : OPENTLV_KIND_CONSTRUCTED;
    return OPENTLV_OK;
}

TEST(TreeWriterModel, MatchesReferenceEncodingForEveryLengthWidthAndByteOrder)
{
    const uint8_t outer[] = {0xDE, 0xAD}, inner[] = {0xBE, 0xEF}, leaf[] = {0x00, 0x12};
    const bytes payload(0x123, 0xAB);
    const opentlv_classifier_t classifier{classify_wide, nullptr};
    for (size_t width = 1; width <= 8; ++width) {
        for (auto order : {OPENTLV_BYTE_ORDER_BIG_ENDIAN, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}) {
            SCOPED_TRACE(testing::Message() << "width " << width << ", order " << order);
            const opentlv_fixed_format_t format{{2}, {width, order}};
            const size_t count = width == 1 ? 0x23 : payload.size();
            const std::vector<opentlv_event_t> events{
                {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{outer, 2}, {}}},
                {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{inner, 2}, {}}},
                {OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{leaf, 2}, {payload.data(), count}}},
                {OPENTLV_EVENT_KIND_END, 0, 0, {}},
                {OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{leaf, 2}, {payload.data(), 0}}},
                {OPENTLV_EVENT_KIND_END, 0, 0, {}},
            };
            const auto reference = structure_model::write(events, format, classifier, 2);
            ASSERT_EQ(OPENTLV_OK, reference.result);
            bytes output(reference.bytes.size());
            opentlv_frame_t frames[2];
            opentlv_tree_writer_t writer{};
            for (size_t capacity = 0; capacity <= 2; ++capacity) {
                SCOPED_TRACE(capacity);
                const auto bounded = structure_model::write(events, format, classifier, capacity);
                ASSERT_EQ(OPENTLV_OK,
                          opentlv_tree_writer_init(&writer, output.data(), output.size(), &format,
                                                   &classifier, frames, capacity));
                opentlv_result_t result = OPENTLV_OK;
                size_t index = 0;
                while (index < events.size() && (result = opentlv_tree_writer_write(
                                                     &writer, &events[index])) == OPENTLV_OK) {
                    ++index;
                }
                EXPECT_EQ(bounded.failed, index);
                EXPECT_EQ(bounded.result, result);
                EXPECT_EQ(bounded.bytes.size(), writer.pos);
            }
            ASSERT_EQ(OPENTLV_OK, opentlv_tree_writer_finish(&writer));
            EXPECT_EQ(reference.bytes, output);
        }
    }
}

} // namespace
