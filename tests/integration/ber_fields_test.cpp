// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.hpp>
#include <gtest/gtest.h>
#include <vector>

namespace {
using namespace opentlv;
using bytes = std::vector<std::uint8_t>;

struct sample {
    std::uint64_t number;
    bytes wire;
};

TEST(BerFields, NumericIdentifiers)
{
    const auto settings = ber::default_limits();
    EXPECT_EQ(11u, settings.max_tag_octets);
    EXPECT_EQ(UINT64_MAX, settings.max_value_octets);
    EXPECT_EQ(32u, settings.max_depth);
    const sample cases[] = {
        {0, {0}},
        {4, {4}},
        {30, {30}},
        {31, {31, 31}},
        {127, {31, 127}},
        {128, {31, 0x81, 0}},
        {16383, {31, 0xff, 0x7f}},
        {16384, {31, 0x81, 0x80, 0}},
        {UINT64_MAX, {31, 0x81, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f}}};
    for (const auto &item : cases) {
        for (unsigned cls = 0; cls != 4; ++cls) {
            for (auto role : {kind::primitive, kind::constructed}) {
                auto wire = item.wire;
                wire[0] |=
                    static_cast<std::uint8_t>((cls << 6) | (role == kind::constructed ? 0x20 : 0));
                const auto tag_class = static_cast<ber::tag_class>(cls);
                std::size_t width = 91;
                ber::identifier id{};
                if (!cls && !item.number) {
                    EXPECT_EQ(result::malformed,
                              ber::identifier_read(settings, {wire.data(), wire.size()}, id));
                    EXPECT_EQ(result::malformed,
                              ber::identifier_measure(settings, tag_class, role, 0, width));
                    EXPECT_EQ(91u, width);
                    continue;
                }
                ASSERT_EQ(result::ok,
                          ber::identifier_measure(settings, tag_class, role, item.number, width));
                ASSERT_EQ(wire.size(), width);
                bytes out(width + 1, 0xaa);
                const auto sentinel = out;
                format_diagnostic diag{};
                EXPECT_EQ(result::buffer_too_short,
                          ber::identifier_encode(settings, tag_class, role, item.number,
                                                 {out.data(), width - 1}, width, &diag));
                EXPECT_EQ(sentinel, out);
                EXPECT_EQ(wire.size(), width);
                EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, diag.field);
                EXPECT_EQ(width, diag.required);
                EXPECT_EQ(width - 1, diag.available);
                ASSERT_EQ(result::ok, ber::identifier_encode(settings, tag_class, role, item.number,
                                                             {out.data(), width}, width, &diag));
                wire.push_back(0xaa);
                EXPECT_EQ(wire, out);
                ASSERT_EQ(result::ok, ber::identifier_read(settings, {out.data(), out.size()}, id));
                EXPECT_EQ(tag_class, id.tag_class);
                EXPECT_EQ(role, id.kind);
                EXPECT_EQ(out.data(), id.raw.data);
                EXPECT_EQ(width, id.raw.size);
                std::uint64_t number = 91;
                ASSERT_EQ(result::ok, ber::identifier_number(settings, id.raw, number));
                EXPECT_EQ(item.number, number);
            }
        }
    }
}

TEST(BerFields, RawWidthSyntaxAndNumericOverflow)
{
    auto settings = ber::default_limits();
    const bytes too_large = {0x9f, 0x82, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0};
    auto wider = too_large;
    wider[1] = 0x81;
    wider.insert(wider.end() - 1, 0x80);
    ber::identifier id{};
    std::uint64_t number = 91;
    format_diagnostic diag{};
    ASSERT_EQ(result::ok, ber::identifier_read(settings, {too_large.data(), too_large.size()}, id));
    EXPECT_EQ(result::overflow, ber::identifier_number(settings, id.raw, number, &diag));
    EXPECT_EQ(result::limit,
              ber::identifier_read(settings, {wider.data(), wider.size()}, id, &diag));
    EXPECT_EQ(too_large.data(), id.raw.data);
    EXPECT_EQ(too_large.size(), id.raw.size);
    settings.max_tag_octets = wider.size();
    ASSERT_EQ(result::ok, ber::identifier_read(settings, {wider.data(), wider.size()}, id));
    EXPECT_EQ(result::overflow, ber::identifier_number(settings, id.raw, number));

    for (const bytes &bad : {bytes{0x9f, 0x1c}, bytes{0x9f, 0x80, 0x1f}, bytes{0x9c, 5}}) {
        EXPECT_EQ(result::malformed,
                  ber::identifier_number(settings, {bad.data(), bad.size()}, number, &diag));
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_TAG, diag.field);
        EXPECT_FALSE(diag.has_required);
    }
    const std::uint8_t partial[] = {0x9f, 0x81};
    EXPECT_EQ(result::truncated, ber::identifier_read(settings, {partial, 2}, id, &diag));
    EXPECT_TRUE(diag.has_offset && diag.has_available);
    EXPECT_EQ(0u, diag.offset);
    EXPECT_EQ(2u, diag.available);
    EXPECT_FALSE(diag.has_required);
    settings.max_tag_octets = 2;
    EXPECT_EQ(result::limit, ber::identifier_read(settings, {partial, 2}, id, &diag));
    std::size_t written = 91;
    EXPECT_EQ(result::limit, ber::identifier_encode(settings, ber::tag_class::application,
                                                    kind::primitive, 128, {}, written));
    EXPECT_EQ(result::invalid_arg,
              ber::identifier_measure(settings, static_cast<ber::tag_class>(-1), kind::primitive, 1,
                                      written));
    EXPECT_EQ(result::invalid_arg,
              ber::identifier_encode(settings, ber::tag_class::private_, static_cast<kind>(-1), 1,
                                     {}, written, &diag));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, diag.result);
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
    EXPECT_EQ(91u, written);
    EXPECT_EQ(91u, number);
}

TEST(BerFields, DefiniteLengthBoundaries)
{
    const sample cases[] = {{0, {0}},
                            {127, {127}},
                            {128, {0x81, 0x80}},
                            {255, {0x81, 0xff}},
                            {256, {0x82, 1, 0}},
                            {65535, {0x82, 0xff, 0xff}},
                            {65536, {0x83, 1, 0, 0}},
                            {UINT64_C(1) << 32, {0x85, 1, 0, 0, 0, 0}},
                            {UINT64_MAX, {0x88, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}}};
    for (const auto &item : cases) {
        std::size_t measured = 0;
        ASSERT_EQ(result::ok, ber::length_measure(item.number, measured));
        ASSERT_EQ(item.wire.size(), measured);
        bytes out(measured + 1, 0xcc);
        const auto sentinel = out;
        std::size_t written = 91;
        format_diagnostic diag{};
        EXPECT_EQ(result::buffer_too_short,
                  ber::length_encode(item.number, {out.data(), measured - 1}, written, &diag));
        EXPECT_EQ(sentinel, out);
        EXPECT_EQ(measured, written);
        EXPECT_EQ(measured, diag.required);
        EXPECT_EQ(measured - 1, diag.available);
        ASSERT_EQ(result::ok,
                  ber::length_encode(item.number, {out.data(), measured}, written, &diag));
        auto expected = item.wire;
        expected.push_back(0xcc);
        EXPECT_EQ(expected, out);
        EXPECT_FALSE(diag.has_offset || diag.has_available || diag.has_required);
        std::uint64_t count = 91;
        ASSERT_EQ(result::ok, ber::length_read({out.data(), out.size()}, count, written));
        EXPECT_EQ(item.number, count);
        EXPECT_EQ(measured, written);
    }
}

TEST(BerFields, PaddedAndInvalidLengths)
{
    bytes field(127, 0);
    field[0] = 0xfe;
    std::size_t consumed = 91;
    std::uint64_t count = 91;
    format_diagnostic diag{};
    for (const auto last : bytes{0, 1}) {
        field.back() = last;
        ASSERT_EQ(result::ok, ber::length_read({field.data(), field.size()}, count, consumed));
        EXPECT_EQ(last, count);
        EXPECT_EQ(127u, consumed);
        std::uint8_t out = 0xcc;
        std::size_t written = 91;
        EXPECT_EQ(result::ok, ber::length_encode(count, {&out, 1}, written));
        EXPECT_EQ(last, out);
        EXPECT_EQ(1u, written);
    }
    field[1] = 1;
    for (std::size_t size = 1; size < field.size(); ++size) {
        EXPECT_EQ(result::truncated,
                  ber::length_read({field.data(), size}, count, consumed, &diag));
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_LENGTH, diag.field);
        EXPECT_EQ(127u, diag.required);
        EXPECT_EQ(size, diag.available);
    }
    EXPECT_EQ(result::overflow,
              ber::length_read({field.data(), field.size()}, count, consumed, &diag));
    const std::uint8_t overflow[] = {0x89, 1, 0, 0, 0, 0, 0, 0, 0, 0};
    EXPECT_EQ(result::overflow, ber::length_read({overflow, sizeof overflow}, count, consumed));
    for (const auto bad : bytes{0x80, 0xff}) {
        EXPECT_EQ(result::malformed, ber::length_read({&bad, 1}, count, consumed, &diag));
        EXPECT_FALSE(diag.has_required);
        EXPECT_EQ(0u, diag.offset);
    }
    EXPECT_EQ(1u, count);
    EXPECT_EQ(127u, consumed);
}
} // namespace
