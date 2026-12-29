// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.hpp>
#include <opentlv/io/format_io.hpp>
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <iterator>
#include <vector>

namespace {
using namespace opentlv;
constexpr std::uint8_t sequence_tag = 0x30, null_tag = 5;
const event open_sequence{event_kind::begin, 0, 0, {{&sequence_tag, 1}, {}}};
const event null_element{event_kind::element, 0, 0, {{&null_tag, 1}, {}}};
const event close_sequence{event_kind::end, 0, 0, {}};

TEST(BerWrite, FlatPreflightPreservesChildrenAndAppendsOneTrailer)
{
    const std::uint8_t children[]{0x30, 0x80, 4, 0x81, 2, 0, 0, 0, 0};
    const element_view element{{&sequence_tag, 1}, {children, sizeof children}};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    read_frame scratch[1];
    logical_size total = 91;
    measurement sizes{};
    ASSERT_EQ(result::ok,
              descriptor.measure(element.tag, sizeof children, sizes, form::indefinite));
    EXPECT_EQ(2u, sizes.prefix);
    EXPECT_EQ(2u, sizes.trailer);
    ASSERT_EQ(result::ok, descriptor.measure_checked(element, total, form::indefinite, scratch, 1));
    EXPECT_EQ(13u, total);
    std::array<std::uint8_t, 15> buffer{};
    buffer.fill(0xcc);
    const auto original = buffer;
    std::size_t written = 42;
    EXPECT_EQ(result::depth, descriptor.encode(element, {buffer.data(), buffer.size()}, written));
    EXPECT_EQ(42u, written);
    EXPECT_EQ(original, buffer);
    format_writer writer;
    ASSERT_EQ(result::ok, writer.init(descriptor, {buffer.data(), 14}, scratch, 1));
    ASSERT_EQ(result::ok, writer.write(null_element.element));
    const auto before = buffer;
    format_diagnostic diag{};
    ASSERT_EQ(result::buffer_too_short, writer.write(element, form::indefinite, &diag));
    EXPECT_EQ(2u, diag.offset);
    EXPECT_EQ(13u, diag.required);
    EXPECT_EQ(12u, diag.available);
    EXPECT_EQ(before, buffer);
    EXPECT_EQ(2u, writer.position());
    ASSERT_EQ(result::ok, writer.extend(buffer.size()));
    ASSERT_EQ(result::ok, writer.write(element, form::indefinite));
    const std::array<std::uint8_t, 15> expected{5, 0, 0x30, 0x80, 0x30, 0x80, 4, 0x81,
                                                2, 0, 0,    0,    0,    0,    0};
    EXPECT_EQ(expected, buffer);
    ASSERT_EQ(result::ok, descriptor.encode(element, {buffer.data(), buffer.size()}, written,
                                            form::definite, scratch, 1));
    EXPECT_EQ(11u, written);
    EXPECT_EQ(9u, buffer[1]);
    EXPECT_TRUE(std::equal(std::begin(children), std::end(children), buffer.begin() + 2));
}

TEST(BerWrite, MalformedDescendantsTakePrecedenceOverCapacity)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    struct sample {
        std::vector<std::uint8_t> bytes;
        result error;
        opentlv_diagnostic_field_t field;
        std::size_t offset;
    };
    const sample cases[] = {
        {{0, 0}, result::malformed, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0},
        {{0x30, 2, 0, 0}, result::malformed, OPENTLV_DIAGNOSTIC_FIELD_TAG, 2},
        {{4, 0x81}, result::truncated, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, 1},
        {{0x30, 0x80, 0, 1}, result::malformed, OPENTLV_DIAGNOSTIC_FIELD_TRAILER, 2},
        {{0x30, 0x80, 5, 0}, result::truncated, OPENTLV_DIAGNOSTIC_FIELD_TRAILER, 4},
        {{0x30, 2, 4, 3, 1, 2, 3}, result::nesting, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 4}};
    for (const auto &s : cases) {
        const element_view element{{&sequence_tag, 1}, {s.bytes.data(), s.bytes.size()}};
        read_frame scratch;
        std::uint8_t byte = 0xd3;
        logical_size total = 89;
        std::size_t written = 43;
        format_diagnostic diag;
        EXPECT_EQ(s.error, descriptor.measure_checked(element, total, form::definite, &scratch, 1,
                                                      {}, &diag));
        EXPECT_EQ(89u, total);
        EXPECT_EQ(s.error, descriptor.encode(element, {&byte, 0}, written, form::indefinite,
                                             &scratch, 1, {}, &diag));
        EXPECT_EQ(s.field, diag.field);
        EXPECT_EQ(s.offset, diag.offset);
        EXPECT_EQ(43u, written);
        EXPECT_EQ(0xd3, byte);
    }
}

TEST(BerWrite, TreeReservesTrailersAndRetriesWithoutRewriting)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    write_frame frames[2];
    format_tree_writer writer;
    std::array<std::uint8_t, 8> buffer;
    buffer.fill(0xcc);
    ASSERT_EQ(result::ok, writer.init(descriptor, {buffer.data(), 4}, frames, 2));
    EXPECT_EQ(result::nesting, writer.write(close_sequence));
    EXPECT_EQ(result::unsupported, writer.write(open_sequence));
    ASSERT_EQ(result::ok, writer.write(open_sequence, form::indefinite));
    EXPECT_EQ(2u, writer.position());
    EXPECT_EQ(0xcc, buffer[2]);
    const auto before = buffer;
    const auto frame = frames[0];
    format_diagnostic diag;
    EXPECT_EQ(result::buffer_too_short, writer.write(open_sequence, 2, &diag));
    EXPECT_EQ(2u, diag.offset);
    EXPECT_EQ(6u, diag.required);
    EXPECT_EQ(2u, diag.available);
    EXPECT_EQ(before, buffer);
    EXPECT_EQ(frame.reserved, frames[0].reserved);
    EXPECT_EQ(1u, writer.depth());
    ASSERT_EQ(result::ok, writer.extend(buffer.size()));
    ASSERT_EQ(result::ok, writer.write(open_sequence, 2));
    const auto inner = buffer;
    EXPECT_EQ(result::nesting, writer.write(close_sequence));
    EXPECT_EQ(inner, buffer);
    ASSERT_EQ(result::ok, writer.write(null_element));
    EXPECT_EQ(result::nesting, writer.write(null_element));
    ASSERT_EQ(result::ok, writer.write(close_sequence));
    ASSERT_EQ(result::ok, writer.write(close_sequence));
    EXPECT_EQ(result::ok, writer.finish());
    const std::array<std::uint8_t, 8> expected{0x30, 0x80, 0x30, 2, 5, 0, 0, 0};
    EXPECT_EQ(expected, buffer);
}

TEST(BerWrite, MixedMeasuredIndefiniteAndUnknownChildrenRespectLimits)
{
    auto limits = opentlv_ber_default_limits();
    limits.max_value_octets = 6;
    limits.max_depth = 2;
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    std::array<std::uint8_t, 32> buffer{};
    write_frame frames[3];
    format_tree_writer writer;
    ASSERT_EQ(result::ok, writer.init(descriptor, {buffer.data(), buffer.size()}, frames, 3));
    ASSERT_EQ(result::ok, writer.write(open_sequence, form::indefinite, 6));
    EXPECT_EQ(result::nesting, writer.write(close_sequence));
    ASSERT_EQ(result::ok, writer.write(open_sequence, form::indefinite));
    EXPECT_EQ(result::depth, writer.write(open_sequence, form::indefinite));
    EXPECT_EQ(result::invalid_arg, writer.write(null_element, form::indefinite));
    ASSERT_EQ(result::ok, writer.write(null_element));
    EXPECT_EQ(result::nesting, writer.write(null_element));
    ASSERT_EQ(result::ok, writer.write(close_sequence));
    ASSERT_EQ(result::ok, writer.write(close_sequence));
    EXPECT_EQ(10u, writer.position());
    const std::uint8_t expected[]{0x30, 0x80, 0x30, 0x80, 5, 0, 0, 0, 0, 0};
    EXPECT_TRUE(std::equal(std::begin(expected), std::end(expected), buffer.begin()));
    limits.max_value_octets = 1;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    ASSERT_EQ(result::ok, writer.init(descriptor, {buffer.data(), buffer.size()}, frames, 3));
    ASSERT_EQ(result::ok, writer.write(open_sequence, form::indefinite));
    EXPECT_EQ(result::limit, writer.write(null_element));
    ASSERT_EQ(result::ok, writer.write(close_sequence));
}

TEST(BerWrite, CheckedSizesDistinguishFormDepthAndOverflow)
{
    format descriptor;
    auto limits = opentlv_ber_default_limits();
    limits.max_depth = 0;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    measurement sizes{7, 8, 9};
    EXPECT_EQ(result::overflow,
              descriptor.measure(open_sequence.element.tag, UINT64_MAX, sizes, form::indefinite));
    EXPECT_EQ(9u, sizes.trailer);
    logical_size total = 123;
    EXPECT_EQ(result::depth, descriptor.measure_checked(open_sequence.element, total));
    EXPECT_EQ(123u, total);
    EXPECT_EQ(result::invalid_arg,
              descriptor.measure(null_element.element.tag, 0, sizes, form::indefinite));
    EXPECT_EQ(result::invalid_arg, descriptor.measure(open_sequence.element.tag, 0, sizes,
                                                      form::indefinite, kind::primitive));
    limits.max_value_octets = 1;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    EXPECT_EQ(result::limit,
              descriptor.measure(open_sequence.element.tag, 2, sizes, form::indefinite));
    ASSERT_EQ(result::ok, descriptor.measure_checked(null_element.element, total));
    EXPECT_EQ(2u, total);
}

TEST(BerWrite, FormAndWorkspaceArgumentsPreserveOutputs)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const auto *ber = &descriptor.native();
    const auto element = to_c(open_sequence.element);
    const opentlv_form_t definite = OPENTLV_FORM_DEFINITE, indefinite = OPENTLV_FORM_INDEFINITE;
    opentlv_tag_t absent{nullptr, 1};
    opentlv_measurement_t sizes{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_measure_form(ber, &element.tag, 0, nullptr, &indefinite, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_measure_form(nullptr, &element.tag, 0, nullptr, &indefinite, &sizes));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_measure_form(ber, nullptr, 0, nullptr, &indefinite, &sizes));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_measure_form(ber, &absent, 0, nullptr, &indefinite, &sizes));
    absent.size = 0;
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_format_measure_form(ber, &absent, 0, nullptr, &indefinite, &sizes));
    EXPECT_EQ(OPENTLV_OK,
              opentlv_format_measure_form(ber, &element.tag, 0, nullptr, &definite, &sizes));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_format_measure_form(ber, &element.tag, UINT64_MAX - 3,
                                                                nullptr, &indefinite, &sizes));
    logical_size total = 47;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_measure_checked(ber, nullptr, nullptr, nullptr,
                                                                   nullptr, 0, &total, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_measure_checked(ber, &element, nullptr, nullptr,
                                                                   nullptr, 1, &total, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_measure_checked(ber, &element, nullptr, nullptr,
                                                                   nullptr, 0, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_measure_checked(nullptr, &element, nullptr, nullptr, nullptr, 0,
                                             &total, nullptr));
    EXPECT_EQ(result::invalid_arg,
              descriptor.measure_checked(open_sequence.element, total, form::indefinite, nullptr, 0,
                                         kind::primitive));
    EXPECT_EQ(47u, total);
    format fixed;
    ASSERT_EQ(result::ok, fixed.init({{1}, {1, byte_order::big_endian}}));
    EXPECT_EQ(result::unsupported,
              fixed.measure(open_sequence.element.tag, 0, sizes, form::indefinite));
}

TEST(BerWrite, InvalidExtensionsAndEndOptionsPreserveFrames)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    opentlv_format_writer_t flat{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_init_workspace(
                                        &flat, nullptr, 0, &descriptor.native(), nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_extend(nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_writer_extend(nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_extend(&flat, 1));
    EXPECT_EQ(OPENTLV_OK, opentlv_format_writer_extend(&flat, 0));
    std::array<std::uint8_t, 8> buffer{};
    write_frame frame;
    format_tree_writer writer;
    ASSERT_EQ(result::ok, writer.init(descriptor, {buffer.data(), buffer.size()}, &frame, 1));
    EXPECT_EQ(result::invalid_arg, writer.extend(7));
    EXPECT_EQ(result::unsupported, writer.write(open_sequence, form::definite));
    ASSERT_EQ(result::ok, writer.write(open_sequence, form::indefinite));
    const auto before = buffer;
    EXPECT_EQ(result::invalid_arg, writer.write(close_sequence, form::indefinite));
    EXPECT_EQ(result::null_arg,
              writer.write({event_kind::element, 0, 0, {{&null_tag, 1}, {nullptr, 1}}}));
    EXPECT_EQ(2u, writer.position());
    EXPECT_EQ(1u, writer.depth());
    EXPECT_EQ(before, buffer);
    EXPECT_EQ(result::ok, writer.write(close_sequence));
}

TEST(BerWrite, InvalidCppOptionsPreserveByteCountAndDiagnostic)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const auto invalid = static_cast<form>(9);
    const auto invalid_kind = static_cast<kind>(9);
    format_diagnostic diag{};
    measurement sizes{};
    logical_size total = 31;
    std::size_t written = 47;
    EXPECT_EQ(result::invalid_arg,
              descriptor.measure(open_sequence.element.tag, 0, sizes, invalid));
    EXPECT_EQ(result::invalid_arg,
              descriptor.measure_checked(open_sequence.element, total, form::definite, nullptr, 0,
                                         invalid_kind, &diag));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, diag.result);
    EXPECT_FALSE(diag.has_offset);
    EXPECT_EQ(result::invalid_arg, descriptor.encode(open_sequence.element, {}, written, invalid));
    format_writer flat;
    ASSERT_EQ(result::ok, flat.init(descriptor, {}));
    EXPECT_EQ(result::invalid_arg, flat.write(open_sequence.element, invalid));
    format_tree_writer tree;
    ASSERT_EQ(result::ok, tree.init(descriptor, {}, nullptr, 0));
    EXPECT_EQ(result::invalid_arg, tree.write(open_sequence, invalid));
    EXPECT_EQ(0u, tree.depth());
    EXPECT_EQ(31u, total);
    EXPECT_EQ(47u, written);
}

#if SIZE_MAX < UINT64_MAX
TEST(BerWrite, LogicalExtentAndParentBudgetPrecedeNativeCapacity)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const logical_size large = UINT64_C(1) + SIZE_MAX;
    measurement sizes{};
    ASSERT_EQ(result::ok,
              descriptor.measure(null_element.element.tag, large, sizes, form::definite));
    EXPECT_EQ(large + 7, sizes.prefix + sizes.value);
    const element_view large_element{null_element.element.tag, {&null_tag, large}};
    std::size_t written = 77;
    EXPECT_EQ(result::native_size, descriptor.encode(large_element, {}, written, form::definite));
    EXPECT_EQ(result::overflow, descriptor.encode({large_element.tag, {&null_tag, UINT64_MAX}}, {},
                                                  written, form::definite));
    EXPECT_EQ(77u, written);
    std::uint8_t output[2]{};
    write_frame frame;
    format_tree_writer tree;
    ASSERT_EQ(result::ok, tree.init(descriptor, {output, sizeof output}, &frame, 1));
    EXPECT_EQ(result::native_size, tree.write(open_sequence, form::definite, large));
    ASSERT_EQ(result::ok, tree.write(open_sequence, form::definite, 0));
    EXPECT_EQ(result::nesting, tree.write({event_kind::element, 0, 0, large_element}));
    EXPECT_EQ(result::ok, tree.write(close_sequence));
}
#endif
} // namespace
