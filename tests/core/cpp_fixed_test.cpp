#include <opentlv/core/formats/fixed.hpp>

#include <gtest/gtest.h>

#include <array>
#include <limits>
#include <utility>

namespace {

static_assert(noexcept(opentlv::element_size({}, {}, std::declval<std::size_t &>())));
static_assert(noexcept(opentlv::read_length({}, {}, std::declval<opentlv::logical_size &>(),
                                            std::declval<std::size_t &>())));

TEST(CppFixed, ConvertsUnknownByteOrdersBetweenCAndCpp)
{
    const auto unknown = opentlv::from_c(OPENTLV_BYTE_ORDER_UNKNOWN);
    EXPECT_EQ(opentlv::byte_order::unknown, unknown);
    EXPECT_EQ(OPENTLV_BYTE_ORDER_UNKNOWN, opentlv::to_c(unknown));

    // 3 is representable by opentlv_byte_order_t in C++17 and has no named enumerator.
    constexpr auto unnamed = static_cast<opentlv_byte_order_t>(3);
    const auto converted = opentlv::from_c(unnamed);
    EXPECT_EQ(static_cast<opentlv::byte_order>(3), converted);
    EXPECT_EQ(OPENTLV_BYTE_ORDER_UNKNOWN, opentlv::to_c(converted));
}

TEST(CppFixed, ConvertsConfigurationByValueAndValidatesHeaderSize)
{
    const opentlv_fixed_format_t formats[] = {
        {{3}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
        {{0}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
        {{1}, {0, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
        {{1}, {9, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
        {{1}, {2, OPENTLV_BYTE_ORDER_UNKNOWN}},
        {{std::numeric_limits<std::size_t>::max()}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    };
    for (const auto &format : formats) {
        const auto converted = opentlv::from_c(format);
        const auto native = opentlv::to_c(converted);
        EXPECT_EQ(format.identifier.size, native.identifier.size);
        EXPECT_EQ(format.length.size, native.length.size);
        EXPECT_EQ(format.length.byte_order, native.length.byte_order);

        std::size_t c_size = 71, cpp_size = 71;
        const auto result = opentlv_fixed_format_header_size(&format, &c_size);
        EXPECT_EQ(opentlv::from_c(result), opentlv::header_size(converted, cpp_size));
        EXPECT_EQ(c_size, cpp_size);
    }
    const opentlv::fixed_format unsupported_order{{1}, {2, static_cast<opentlv::byte_order>(97)}};
    std::size_t size = 71;
    EXPECT_EQ(opentlv::result::invalid_arg, opentlv::header_size(unsupported_order, size));
    EXPECT_EQ(71u, size);
}

TEST(CppFixed, MeasuresElementsAndPreservesSizeOnError)
{
    const opentlv::fixed_format format{{2}, {1, opentlv::byte_order::big_endian}};
    const uint8_t tag[] = {0, 4};
    const uint8_t payload[] = {8, 9};
    const opentlv::
        element_view
            elements
                [] =
                    {
                        {{tag, 2}, {payload, 2}},   {{tag, 2}, {nullptr, 0}},
                        {{tag, 1}, {payload, 2}},   {{tag, 2}, {nullptr, 2}},
                        {{tag, 2}, {payload, 256}}, // Measurement only inspects the descriptor.
                    };
    const auto c_format = opentlv::to_c(format);
    for (const auto &element : elements) {
        const auto c_element = opentlv::to_c(element);
        std::size_t c_size = 75, cpp_size = 75;
        const auto result = opentlv_fixed_format_element_size(&c_format, &c_element, &c_size);
        EXPECT_EQ(opentlv::from_c(result), opentlv::element_size(format, element, cpp_size));
        EXPECT_EQ(c_size, cpp_size);
    }
}

TEST(CppFixed, ReadsAndWritesExactlyTheSelectedFieldInBothOrders)
{
    const opentlv::byte_order orders[] = {opentlv::byte_order::little_endian,
                                          opentlv::byte_order::big_endian};
    for (const auto order : orders) {
        const opentlv::fixed_length field{2, order};
        const auto c_field = opentlv::to_c(field);
        std::array<uint8_t, 3> cpp_wire{0xcc, 0xcc, 0xcc}, c_wire = cpp_wire;
        std::size_t c_written = 0, cpp_written = 0;
        ASSERT_EQ(OPENTLV_OK, opentlv_fixed_length_write(&c_field, 0x1234, c_wire.data(),
                                                         c_wire.size(), &c_written));
        const opentlv::mutable_byte_view output{cpp_wire.data(), cpp_wire.size()};
        ASSERT_EQ(opentlv::result::ok, opentlv::write_length(field, 0x1234, output, cpp_written));
        EXPECT_EQ(c_wire, cpp_wire);
        EXPECT_EQ(c_written, cpp_written);
        EXPECT_EQ(0xcc, cpp_wire.back());

        opentlv::logical_size cpp_decoded = 0;
        opentlv_size_t c_decoded = 0;
        std::size_t c_consumed = 0, cpp_consumed = 0;
        ASSERT_EQ(OPENTLV_OK, opentlv_fixed_length_read(&c_field, c_wire.data(), c_wire.size(),
                                                        &c_decoded, &c_consumed));
        ASSERT_EQ(opentlv::result::ok,
                  opentlv::read_length(field, {cpp_wire.data(), cpp_wire.size()}, cpp_decoded,
                                       cpp_consumed));
        EXPECT_EQ(c_decoded, cpp_decoded);
        EXPECT_EQ(0x1234u, cpp_decoded);
        EXPECT_EQ(c_consumed, cpp_consumed);
        EXPECT_EQ(2u, cpp_consumed);
    }
}

TEST(CppFixed, PreservesFieldOutputsAndReportsTruncation)
{
    const opentlv::fixed_length field{2, opentlv::byte_order::big_endian};
    uint8_t octet = 0xe1;
    opentlv::logical_size decoded = 213;
    std::size_t count = 81;
    EXPECT_EQ(opentlv::result::truncated, opentlv::read_length(field, {&octet, 1}, decoded, count));
    EXPECT_EQ(213u, decoded);
    EXPECT_EQ(1u, count);
    const opentlv::fixed_length invalid{0, field.order};
    EXPECT_EQ(opentlv::result::invalid_arg, opentlv::read_length(invalid, {}, decoded, count));
    EXPECT_EQ(213u, decoded);
    EXPECT_EQ(1u, count);

    ASSERT_EQ(opentlv::result::ok, opentlv::write_length(field, 25, {}, count));
    EXPECT_EQ(2u, count);
    count = 81;
    EXPECT_EQ(opentlv::result::buffer_too_short,
              opentlv::write_length(field, 25, {&octet, 0}, count));
    EXPECT_EQ(81u, count);
    EXPECT_EQ(0xe1, octet);
    EXPECT_EQ(opentlv::result::buffer_too_short,
              opentlv::write_length(field, 25, {&octet, 1}, count));
    EXPECT_EQ(81u, count);
    EXPECT_EQ(0xe1, octet);
    EXPECT_EQ(opentlv::result::invalid_length,
              opentlv::write_length(field, 65536, {&octet, 1}, count));
    EXPECT_EQ(81u, count);
    EXPECT_EQ(0xe1, octet);
}

} // namespace
