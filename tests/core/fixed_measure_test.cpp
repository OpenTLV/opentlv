#include <opentlv/core/formats/fixed.hpp>

#include <gtest/gtest.h>

#include <algorithm>

namespace {

constexpr uint8_t byte = 0xa5;
constexpr opentlv_fixed_format_t oneByteFields{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
constexpr opentlv_element_t emptyElement{{&byte, 1}, {nullptr, 0}};

void ExpectHeaderError(opentlv_result_t expected, const opentlv_fixed_format_t *format)
{
    size_t size = 37;
    EXPECT_EQ(expected, opentlv_fixed_format_header_size(format, &size));
    EXPECT_EQ(37u, size);
}

void ExpectElementError(opentlv_result_t expected, const opentlv_fixed_format_t *format,
                        const opentlv_element_t *element)
{
    size_t size = 37;
    EXPECT_EQ(expected, opentlv_fixed_format_element_size(format, element, &size));
    EXPECT_EQ(37u, size);
}

TEST(FixedMeasurement, CountsEveryOctetOfAnOpaqueTag)
{
    const uint8_t tag[] = {0x00, 0x00, 0xff, 0x10, 0x80, 0x00, 0x92, 0x40, 0x01, 0x00};
    const uint8_t payload[] = {0x01, 0x00, 0xff};
    for (const auto order : {OPENTLV_BYTE_ORDER_BIG_ENDIAN, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}) {
        SCOPED_TRACE(order);
        const opentlv_fixed_format_t format{{sizeof tag}, {2, order}};
        opentlv_element_t element{{tag, sizeof tag}, {payload, sizeof payload}};
        size_t size = 0;
        ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_header_size(&format, &size));
        EXPECT_EQ(12u, size);
        ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_element_size(&format, &element, &size));
        EXPECT_EQ(15u, size);

        element.value = {nullptr, 0};
        ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_element_size(&format, &element, &size));
        EXPECT_EQ(12u, size);
    }
}

TEST(FixedMeasurement, RequiresFormatElementAndOutputPointers)
{
    ExpectHeaderError(OPENTLV_ERR_NULL_ARG, nullptr);
    ExpectElementError(OPENTLV_ERR_NULL_ARG, nullptr, &emptyElement);
    ExpectElementError(OPENTLV_ERR_NULL_ARG, &oneByteFields, nullptr);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_fixed_format_header_size(&oneByteFields, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_fixed_format_element_size(&oneByteFields, &emptyElement, nullptr));
}

TEST(FixedMeasurement, RejectsInvalidFieldDefinitions)
{
    const opentlv_fixed_format_t invalid[] = {
        {{0}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
        {{1}, {0, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
        {{1}, {9, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
        {{1}, {1, OPENTLV_BYTE_ORDER_UNKNOWN}},
    };
    for (const auto &format : invalid) {
        SCOPED_TRACE(::testing::Message()
                     << "tag width " << format.identifier.size << ", length width "
                     << format.length.size << ", order " << format.length.byte_order);
        const opentlv_element_t element{{&byte, format.identifier.size}, {nullptr, 0}};
        ExpectHeaderError(OPENTLV_ERR_INVALID_ARG, &format);
        ExpectElementError(OPENTLV_ERR_INVALID_ARG, &format, &element);
    }
}

TEST(FixedMeasurement, MeasuresAnExactNativeHeaderAndRejectsTheNextWidth)
{
    // Measurement uses the descriptors alone, even when the header spans SIZE_MAX octets.
    opentlv_fixed_format_t format{{SIZE_MAX - 8}, {8, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};
    opentlv_element_t element{{&byte, format.identifier.size}, {nullptr, 0}};
    size_t size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_header_size(&format, &size));
    EXPECT_EQ(SIZE_MAX, size);
    size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_element_size(&format, &element, &size));
    EXPECT_EQ(SIZE_MAX, size);

    ++format.identifier.size;
    element.tag.size = format.identifier.size;
    ExpectHeaderError(OPENTLV_ERR_OVERFLOW, &format);
    ExpectElementError(OPENTLV_ERR_OVERFLOW, &format, &element);
}

TEST(FixedElementSize, RejectsMismatchedTagWidths)
{
    const uint8_t bytes[] = {0x00, 0xa5};
    const opentlv_tag_t tags[] = {{nullptr, 0}, {bytes, 0}, {bytes, sizeof bytes}};
    for (const auto &tag : tags) {
        SCOPED_TRACE(tag.size);
        const opentlv_element_t element{tag, {nullptr, 0}};
        ExpectElementError(OPENTLV_ERR_INVALID_TAG_SIZE, &oneByteFields, &element);
    }
}

TEST(FixedElementSize, RequiresDataPointersForNonemptyFields)
{
    const opentlv_element_t missingTag{{nullptr, 1}, {nullptr, 0}};
    const opentlv_element_t missingPayload{{&byte, 1}, {nullptr, 1}};
    ExpectElementError(OPENTLV_ERR_NULL_ARG, &oneByteFields, &missingTag);
    ExpectElementError(OPENTLV_ERR_NULL_ARG, &oneByteFields, &missingPayload);
}

TEST(FixedElementSize, ReportsDescriptorErrorsBeforeWireLengthAndOverflow)
{
    const opentlv_fixed_format_t format{{SIZE_MAX}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_element_t element{{&byte, 1}, {nullptr, 256}};
    ExpectElementError(OPENTLV_ERR_INVALID_TAG_SIZE, &format, &element);

    element.tag.size = SIZE_MAX;
    ExpectElementError(OPENTLV_ERR_NULL_ARG, &format, &element);

    element.value.data = &byte;
    ExpectElementError(OPENTLV_ERR_INVALID_LENGTH, &format, &element);
}

TEST(FixedElementSize, EnforcesWireAndNativePayloadLimitsForEachWidth)
{
    constexpr opentlv_size_t wireMaxima[] = {
        0xff,
        0xffff,
        0xffffff,
        UINT32_MAX,
        UINT64_C(0xffffffffff),
        UINT64_C(0xffffffffffff),
        UINT64_C(0xffffffffffffff),
        UINT64_MAX,
    };
    for (size_t width = 1; width <= 8; ++width) {
        SCOPED_TRACE(width);
        const opentlv_fixed_format_t format{{1}, {width, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
        const size_t header = 1 + width;
        const opentlv_size_t wireMax = wireMaxima[width - 1];
        const opentlv_size_t maxPayload = std::min<uintmax_t>(wireMax, SIZE_MAX - header);
        // Only the declared count contributes to measurement. One byte of storage is enough.
        opentlv_element_t element{{&byte, 1}, {&byte, maxPayload}};
        size_t size = 0;
        ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_element_size(&format, &element, &size));
        EXPECT_EQ(header + static_cast<size_t>(maxPayload), size);
        size_t cpp_size = 0;
        const auto cpp_format = opentlv::from_c(format);
        ASSERT_EQ(opentlv::result::ok,
                  opentlv::element_size(cpp_format, opentlv::from_c(element), cpp_size));
        EXPECT_EQ(size, cpp_size);

        if (maxPayload < OPENTLV_SIZE_MAX) {
            ++element.value.size;
            const auto error =
                maxPayload == wireMax ? OPENTLV_ERR_INVALID_LENGTH : OPENTLV_ERR_OVERFLOW;
            ExpectElementError(error, &format, &element);
            EXPECT_EQ(opentlv::from_c(error),
                      opentlv::element_size(cpp_format, opentlv::from_c(element), cpp_size));
            EXPECT_EQ(size, cpp_size);
        }
    }
}

#if SIZE_MAX < UINT64_MAX
TEST(FixedElementSize, RejectsAWireLengthAboveTheNativeSizeRange)
{
    const opentlv_fixed_format_t format{{1}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_element_t element{{&byte, 1}, {&byte, static_cast<opentlv_size_t>(SIZE_MAX) + 1}};
    ExpectElementError(OPENTLV_ERR_NATIVE_SIZE, &format, &element);
    ExpectElementError(OPENTLV_ERR_NATIVE_SIZE, &oneByteFields, &element);
    size_t size = 37;
    EXPECT_EQ(opentlv::result::native_size,
              opentlv::element_size(opentlv::from_c(format), opentlv::from_c(element), size));
    EXPECT_EQ(37u, size);
}
#endif

} // namespace
