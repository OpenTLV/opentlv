#include <opentlv/tlv.hpp>

#include "../baselines/v0.2.0/renames.h"
#include "../baselines/v0.1.0/fixed-behavior.hpp"
#include "../io/expect_view.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <ostream>
#include <random>
#include <vector>

namespace opentlv_test::v0_1_0 {

void PrintTo(const WireRecord &record, std::ostream *out)
{
    *out << (record.order == OPENTLV_BYTE_ORDER_BIG_ENDIAN ? "BigEndian" : "LittleEndian")
         << record.lengthWidth;
}

} // namespace opentlv_test::v0_1_0

namespace {

namespace baseline = opentlv_test::v0_1_0;
using Bytes = std::vector<uint8_t>;

class FixedRoundTrip : public testing::TestWithParam<baseline::WireRecord> {
protected:
    const opentlv_fixed_length_t length{GetParam().lengthWidth, GetParam().order};
    const opentlv_fixed_format_t format{{2}, length};
};

TEST_P(FixedRoundTrip, ReadsAndWritesGoldenBytes)
{
    const Bytes &golden = GetParam().bytes;
    const uint8_t tag[] = {0x00, 0xa7};
    const uint8_t value[] = {0x00, 0xff, 0x80};
    const opentlv_element_t source{{tag, sizeof tag}, {value, sizeof value}};
    Bytes encoded(golden.size(), 0xcc);
    size_t written = 0;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_element_write(encoded.data(), encoded.size(), &format, &source, &written));
    EXPECT_EQ(golden.size(), written);
    EXPECT_EQ(golden, encoded);

    opentlv_element_t decoded{};
    size_t consumed = 0;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_element_read(golden.data(), golden.size(), &format, &decoded, &consumed));
    EXPECT_EQ(golden.size(), consumed);
    ASSERT_EQ(golden.data(), decoded.tag.data);
    ASSERT_EQ(2u, decoded.tag.size);
    ASSERT_EQ(golden.data() + golden.size() - 3, decoded.value.data);
    ASSERT_EQ(3u, decoded.value.size);
}

TEST_P(FixedRoundTrip, RoundTripsBoundedBinaryValuesAtLengthBoundaries)
{
    constexpr uint32_t seed = 0x26f1u;
    std::mt19937 random(seed);
    for (const size_t tagWidth : {1u, 2u, 9u}) {
        const opentlv_fixed_format_t layout{{tagWidth}, length};
        const auto cppLayout = opentlv::from_c(layout);
        for (const size_t count : {0u, 1u, 127u, 254u, 255u, 256u, 257u, 513u}) {
            SCOPED_TRACE(testing::Message() << "seed " << seed << ", tag bytes " << tagWidth
                                            << ", value bytes " << count);
            Bytes tag(tagWidth), value(count);
            const auto nextByte = [&random] { return static_cast<uint8_t>(random()); };
            std::generate(tag.begin(), tag.end(), nextByte);
            std::generate(value.begin(), value.end(), nextByte);
            const opentlv_element_t source{{tag.data(), tag.size()}, {value.data(), count}};
            const size_t header = tagWidth + length.size;
            Bytes output(header + count, 0xcc);
            Bytes cppOutput = output;
            size_t written = 93, cppWritten = 93;
            const auto result =
                opentlv_element_write(output.data(), output.size(), &layout, &source, &written);
            ASSERT_EQ(opentlv::from_c(result),
                      opentlv::write(cppLayout, {cppOutput.data(), cppOutput.size()},
                                     opentlv::from_c(source), cppWritten));
            ASSERT_EQ(written, cppWritten);
            ASSERT_EQ(output, cppOutput);
            if (length.size == 1 && count > 255) {
                EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, result);
                EXPECT_EQ(93u, written);
                EXPECT_EQ(Bytes(output.size(), 0xcc), output);
                continue;
            }

            ASSERT_EQ(OPENTLV_OK, result);
            // The bounded corpus uses at most two significant length octets.
            Bytes field(length.size, 0);
            field.front() = static_cast<uint8_t>(count % 256);
            if (field.size() > 1) {
                field[1] = static_cast<uint8_t>(count / 256);
            }
            if (length.byte_order == OPENTLV_BYTE_ORDER_BIG_ENDIAN) {
                std::reverse(field.begin(), field.end());
            }
            size_t measured = 0;
            ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_element_size(&layout, &source, &measured));
            EXPECT_EQ(output.size(), measured);
            ASSERT_EQ(output.size(), written);
            EXPECT_TRUE(std::equal(tag.begin(), tag.end(), output.begin()));
            EXPECT_TRUE(std::equal(field.begin(), field.end(), output.begin() + tagWidth));
            EXPECT_TRUE(std::equal(value.begin(), value.end(), output.begin() + header));

            // Each reader borrows the record produced by the other language's writer.
            opentlv_element_t decoded{};
            opentlv::element_view cppDecoded{};
            size_t consumed = 0, cppConsumed = 0;
            ASSERT_EQ(OPENTLV_OK, opentlv_element_read(cppOutput.data(), cppWritten, &layout,
                                                       &decoded, &consumed));
            ASSERT_EQ(opentlv::result::ok,
                      opentlv::read(cppLayout, {output.data(), written}, cppDecoded, cppConsumed));
            EXPECT_EQ(written, consumed);
            EXPECT_EQ(consumed, cppConsumed);
            opentlv_test::ExpectView(
                {{cppOutput.data(), tagWidth}, {cppOutput.data() + header, count}}, decoded);
            opentlv_test::ExpectView({{output.data(), tagWidth}, {output.data() + header, count}},
                                     opentlv::to_c(cppDecoded));
        }
    }
}

TEST_P(FixedRoundTrip, CommitsOnlyCompleteRecordsInAnAdjacentStream)
{
    const uint8_t firstTag[] = {0xfe, 0x00};
    const opentlv_element_t empty{{firstTag, 2}, {nullptr, 0}};
    Bytes golden(2 + length.size, 0);
    golden[0] = 0xfe;
    const size_t boundary = golden.size();
    const Bytes &second = GetParam().bytes;
    golden.insert(golden.end(), second.begin(), second.end());
    const opentlv_element_t binary{{second.data(), 2}, {second.data() + second.size() - 3, 3}};

    Bytes stream(golden.size(), 0xcc);
    Bytes cppStream = stream;
    const auto cppFormat = opentlv::from_c(format);
    opentlv_writer_t writer{};
    opentlv::writer cppWriter;
    ASSERT_EQ(OPENTLV_OK, opentlv_writer_init(&writer, stream.data(), stream.size(), &format));
    ASSERT_EQ(opentlv::result::ok, cppWriter.init(cppFormat, {cppStream.data(), cppStream.size()}));
    ASSERT_EQ(OPENTLV_OK, opentlv_writer_write(&writer, &empty));
    ASSERT_EQ(opentlv::result::ok, cppWriter.write(opentlv::from_c(empty)));
    ASSERT_EQ(boundary, writer.pos);
    EXPECT_EQ(writer.pos, cppWriter.position());
    ASSERT_EQ(OPENTLV_OK, opentlv_writer_write(&writer, &binary));
    ASSERT_EQ(opentlv::result::ok, cppWriter.write(opentlv::from_c(binary)));
    ASSERT_EQ(golden.size(), writer.pos);
    EXPECT_EQ(writer.pos, cppWriter.position());
    ASSERT_EQ(golden, stream);
    ASSERT_EQ(stream, cppStream);

    for (size_t suffix = 0; suffix <= second.size(); ++suffix) {
        SCOPED_TRACE(suffix);
        opentlv_reader_t reader{};
        opentlv_element_t view{};
        opentlv::reader cppReader;
        opentlv::element_view cppView{};
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_reader_init(&reader, stream.data(), boundary + suffix, &format));
        ASSERT_EQ(opentlv::result::ok,
                  cppReader.init(cppFormat, {stream.data(), boundary + suffix}));
        const auto next = [&] {
            const auto result = opentlv_reader_next(&reader, &view);
            EXPECT_EQ(opentlv::from_c(result), cppReader.next(cppView));
            EXPECT_EQ(reader.pos, cppReader.position());
            opentlv_test::ExpectView(view, opentlv::to_c(cppView));
            return result;
        };
        ASSERT_EQ(OPENTLV_OK, next());
        EXPECT_EQ(boundary, reader.pos);
        EXPECT_EQ(stream.data(), view.tag.data);
        EXPECT_EQ(2u, view.tag.size);
        EXPECT_EQ(stream.data() + boundary, view.value.data);
        EXPECT_EQ(0u, view.value.size);

        if (suffix == second.size()) {
            ASSERT_EQ(OPENTLV_OK, next());
            EXPECT_EQ(golden.size(), reader.pos);
            EXPECT_EQ(stream.data() + boundary, view.tag.data);
            EXPECT_EQ(2u, view.tag.size);
            EXPECT_EQ(stream.data() + stream.size() - 3, view.value.data);
            EXPECT_EQ(3u, view.value.size);
            EXPECT_EQ(OPENTLV_END, next());
        } else {
            EXPECT_EQ(suffix == 0 ? OPENTLV_END : OPENTLV_ERR_TRUNCATED, next());
            EXPECT_EQ(boundary, reader.pos);
            EXPECT_EQ(stream.data(), view.tag.data);
            EXPECT_EQ(2u, view.tag.size);
            EXPECT_EQ(stream.data() + boundary, view.value.data);
            EXPECT_EQ(0u, view.value.size);
        }
    }
}

TEST_P(FixedRoundTrip, ReportsShortAppendsBeyondAOneBytePosition)
{
    const Bytes &record = GetParam().bytes;
    const opentlv_element_t element{{record.data(), 2}, {record.data() + record.size() - 3, 3}};
    const auto cppElement = opentlv::from_c(element);
    const auto cppFormat = opentlv::from_c(format);
    const size_t prefixRecords = UINT8_MAX / record.size() + 1;
    const size_t boundary = prefixRecords * record.size();
    constexpr uint8_t guard = 0xcc;

    Bytes committed{guard};
    for (size_t i = 0; i < prefixRecords; ++i) {
        committed.insert(committed.end(), record.begin(), record.end());
    }
    Bytes complete = committed;
    complete.insert(complete.end(), record.begin(), record.end());
    complete.push_back(guard);
    committed.resize(complete.size(), guard);

    for (size_t remaining = 0; remaining <= record.size(); ++remaining) {
        SCOPED_TRACE(testing::Message()
                     << "committed bytes " << boundary << ", remaining bytes " << remaining);
        Bytes output(complete.size(), guard), cppOutput = output;
        const size_t capacity = boundary + remaining;
        opentlv_writer_t writer{};
        opentlv::writer cppWriter;
        ASSERT_EQ(OPENTLV_OK, opentlv_writer_init(&writer, output.data() + 1, capacity, &format));
        ASSERT_EQ(opentlv::result::ok, cppWriter.init(cppFormat, {cppOutput.data() + 1, capacity}));
        for (size_t i = 0; i < prefixRecords; ++i) {
            ASSERT_EQ(OPENTLV_OK, opentlv_writer_write(&writer, &element));
            ASSERT_EQ(opentlv::result::ok, cppWriter.write(cppElement));
        }
        ASSERT_EQ(boundary, writer.pos);
        ASSERT_EQ(boundary, cppWriter.position());

        const bool fits = remaining == record.size();
        const auto result = fits ? OPENTLV_OK : OPENTLV_ERR_BUFFER_TOO_SHORT;
        opentlv_diagnostic_t details{OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_TAG, 11, 12,
                                     13};
        auto cppDetails = opentlv::from_c(details);
        EXPECT_EQ(result, opentlv_writer_write_with_diagnostic(&writer, &element, &details));
        EXPECT_EQ(opentlv::from_c(result), cppWriter.write(cppElement, &cppDetails));
        for (const auto &actual : {details, opentlv::to_c(cppDetails)}) {
            EXPECT_EQ(result, actual.result);
            EXPECT_EQ(fits ? OPENTLV_DIAGNOSTIC_FIELD_NONE : OPENTLV_DIAGNOSTIC_FIELD_ELEMENT,
                      actual.field);
            EXPECT_EQ(fits ? 0u : boundary, actual.offset);
            EXPECT_EQ(fits ? 0u : record.size(), actual.required);
            EXPECT_EQ(fits ? 0u : remaining, actual.available);
        }
        EXPECT_EQ(fits ? capacity : boundary, writer.pos);
        EXPECT_EQ(writer.pos, cppWriter.position());
        EXPECT_EQ(fits ? complete : committed, output);
        EXPECT_EQ(output, cppOutput);
    }
}

INSTANTIATE_TEST_SUITE_P(WireLayouts, FixedRoundTrip, testing::ValuesIn(baseline::records),
                         testing::PrintToStringParamName{});

} // namespace
