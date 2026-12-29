// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/document/document.hpp>
#include <opentlv/io/format_io.hpp>
#include <gtest/gtest.h>
#include <array>
#include <vector>

namespace {
using namespace opentlv;
using bytes = std::vector<std::uint8_t>;

TEST(Ber, IdentifierAndLengthBoundaries)
{
    format ber;
    ASSERT_EQ(result::ok, ber.init_ber());
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_init_ber(nullptr, nullptr));
    EXPECT_FALSE(ber.supports(format_capability::size_preserving));
    EXPECT_TRUE(ber.supports(format_capability::measured_begin));
    EXPECT_FALSE(ber.supports(format_capability::unmeasured_begin));
    struct sample {
        bytes tag;
        bytes length;
        std::size_t count;
        kind role;
    };
    const sample cases[] = {
        {{0x42}, {0}, 0, kind::primitive},
        {{0x1e}, {0x7f}, 127, kind::primitive},
        {{0x7f, 0x1f}, {0x81, 0x80}, 128, kind::constructed},
        {{0x9f, 0x7f}, {0x81, 0xff}, 255, kind::primitive},
        {{0xdf, 0x81, 0x00}, {1}, 1, kind::primitive},
        {{0xdf, 0x81, 0x00}, {0x82, 1, 0}, 256, kind::primitive},
        {{0xff, 0xff, 0x7f}, {0x82, 0xff, 0xff}, 65535, kind::constructed},
    };
    for (const auto &s : cases) {
        auto wire = s.tag;
        wire.insert(wire.end(), s.length.begin(), s.length.end());
        const auto prefix = wire.size();
        wire.insert(wire.end(), s.count, 0xaa);
        if (s.role == kind::constructed) {
            // One primitive child fills the complete outer content interval.
            const bool long_length = s.count > 128;
            const std::size_t child_size = s.count - (long_length ? 4 : 2);
            wire[prefix] = 4;
            if (long_length) {
                wire[prefix + 1] = 0x82;
                wire[prefix + 2] = static_cast<uint8_t>(child_size >> 8);
                wire[prefix + 3] = static_cast<uint8_t>(child_size);
            } else {
                wire[prefix + 1] = static_cast<uint8_t>(child_size);
            }
        }
        decoded item;
        ASSERT_EQ(result::ok, ber.decode({wire.data(), wire.size()}, item));
        EXPECT_EQ(wire.data(), item.element.tag.data);
        EXPECT_EQ(s.tag.size(), item.element.tag.size);
        EXPECT_EQ(wire.data() + s.tag.size(), item.length.data);
        EXPECT_EQ(s.length.size(), item.length.size);
        EXPECT_EQ(prefix, item.framing.value_begin);
        EXPECT_EQ(wire.size(), item.framing.extent);
        EXPECT_EQ(s.count, item.element.value.size);
        EXPECT_EQ(to_c(s.role), item.framing.kind);

        bytes encoded(wire.size(), 0xcc);
        std::size_t written = 0;
        ASSERT_EQ(result::ok,
                  ber.encode(item.element, {encoded.data(), encoded.size()}, written, s.role));
        EXPECT_EQ(wire.size(), written);
        EXPECT_EQ(wire, encoded);
    }
    measurement sizes{7, 8, 9};
    const uint8_t tag = 0x42;
    EXPECT_EQ(result::ok, ber.measure({&tag, 1}, 65536, sizes));
    EXPECT_EQ(result::invalid_arg, ber.measure({&tag, 1}, 0, sizes, kind::constructed));
    EXPECT_EQ(5u, sizes.prefix);
}

TEST(Ber, EmptyInputAtAnElementBoundary)
{
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_format_t ber{};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_ber(&ber, &limits));
    const uint8_t byte = 0x1f;
    opentlv_decoded_t item{};
    item.framing.extent = 97;
    item.element.tag = {&byte, 1};
    for (const uint8_t *input : std::array<const uint8_t *, 2>{nullptr, &byte}) {
        opentlv_format_diagnostic_t diag{};
        ASSERT_EQ(OPENTLV_END, opentlv_format_decode(&ber, input, 0, &item, &diag));
        EXPECT_EQ(OPENTLV_END, diag.result);
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
        EXPECT_FALSE(diag.has_offset || diag.has_required || diag.has_available);
        EXPECT_EQ(97u, item.framing.extent);
        EXPECT_EQ(&byte, item.element.tag.data);
        EXPECT_EQ(1u, item.element.tag.size);
    }
}

TEST(Ber, RejectsInvalidFramingAndReportsTheAffectedField)
{
    format ber;
    ASSERT_EQ(result::ok, ber.init_ber());
    struct sample {
        bytes wire;
        result code;
        opentlv_diagnostic_field_t field;
        std::size_t offset, required;
    };
    const auto tag = OPENTLV_DIAGNOSTIC_FIELD_TAG;
    const auto length = OPENTLV_DIAGNOSTIC_FIELD_LENGTH;
    const sample cases[] = {
        {{0x1f}, result::truncated, tag, 0, 0},
        {{0x1f, 0x81}, result::truncated, tag, 0, 0},
        {{0, 0}, result::malformed, tag, 0, 0},
        {{0x20, 0}, result::malformed, tag, 0, 0},
        {{0x1f, 0x1e, 0}, result::malformed, tag, 0, 0},
        {{0x1f, 0x80, 0x1f, 0}, result::malformed, tag, 0, 0},
        {{0x1f, 0x81, 0x80, 0x00}, result::truncated, length, 4, 1},
        {{0x04}, result::truncated, length, 1, 1},
        {{0x04, 0x80}, result::malformed, length, 1, 0},
        {{0x04, 0xff}, result::malformed, length, 1, 0},
        {{0x04, 0x83}, result::truncated, length, 1, 4},
        {{0x04, 0x81}, result::truncated, length, 1, 2},
        {{0x04, 0x82, 0x01}, result::truncated, length, 1, 3},
        {{0x04, 0x81, 0x7f}, result::truncated, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 3, 127},
        {{0x04, 0x82, 0, 0xff}, result::truncated, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 4, 255},
        {{0x04, 0x82, 0xff, 0xff}, result::truncated, OPENTLV_DIAGNOSTIC_FIELD_VALUE, 4, 65535},
    };
    decoded item{};
    item.framing.extent = 97;
    for (const auto &s : cases) {
        format_diagnostic diag{};
        const byte_view input{s.wire.data(), s.wire.size()};
        EXPECT_EQ(s.code, ber.decode(input, item));
        ASSERT_EQ(s.code, ber.decode(input, item, &diag));
        EXPECT_EQ(to_c(s.code), diag.result);
        EXPECT_EQ(s.field, diag.field);
        EXPECT_EQ(1, diag.has_offset);
        EXPECT_EQ(s.offset, diag.offset);
        EXPECT_EQ(s.required != 0, diag.has_required != 0);
        EXPECT_EQ(s.required, diag.required);
        EXPECT_EQ(1, diag.has_available);
        EXPECT_EQ(input.size - s.offset, diag.available);
        EXPECT_EQ(97u, item.framing.extent);
    }
    kind role = kind::constructed;
    for (const bytes &id : {bytes{4, 0}, bytes{0x1f}, bytes{0x1f, 0x80}}) {
        EXPECT_EQ(result::malformed, ber.classify({id.data(), id.size()}, role));
        EXPECT_EQ(kind::constructed, role);
    }
}

TEST(Ber, RelaysMeasuredContainersAndResumesAfterSkip)
{
    const std::array<uint8_t, 9> wire{0x30, 5, 2, 1, 1, 0x42, 0, 0xa0, 0};
    format ber;
    ASSERT_EQ(result::ok, ber.init_ber());
    format_tree_reader reader;
    format_tree_writer writer;
    read_frame input_frame;
    write_frame output_frame;
    std::array<uint8_t, wire.size()> output{};
    ASSERT_EQ(result::ok, reader.init(ber, {wire.data(), wire.size()}, &input_frame, 1));
    ASSERT_EQ(result::ok, writer.init(ber, {output.data(), output.size()}, &output_frame, 1));
    const event_kind kinds[] = {event_kind::begin, event_kind::element, event_kind::element,
                                event_kind::end,   event_kind::begin,   event_kind::end};
    const std::size_t offsets[] = {0, 2, 5, 0, 7, 7};
    event item;
    for (std::size_t i = 0; i < std::size(kinds); ++i) {
        ASSERT_EQ(result::ok, reader.next(item));
        EXPECT_EQ(kinds[i], item.kind);
        EXPECT_EQ(offsets[i], item.offset);
        if (item.kind == event_kind::begin) {
            const auto before = output;
            EXPECT_EQ(result::unsupported, writer.write(item));
            EXPECT_EQ(before, output);
            EXPECT_EQ(offsets[i], writer.position());
            ASSERT_EQ(result::ok, writer.write(item, item.element.value.size));
        } else {
            ASSERT_EQ(result::ok, writer.write(item));
        }
    }
    EXPECT_EQ(result::end, reader.next(item));
    EXPECT_EQ(result::ok, writer.finish());
    EXPECT_EQ(wire, output);

    const uint8_t crossing[] = {0x30, 2, 4, 1, 0x42, 0};
    read_frame scratch;
    ASSERT_EQ(result::ok,
              reader.init(ber, {crossing, sizeof crossing}, &input_frame, 1, &scratch, 1));
    ASSERT_EQ(result::ok, reader.next(item));
    format_diagnostic diag{};
    ASSERT_EQ(result::nesting, reader.next(item, &diag));
    EXPECT_EQ(4u, diag.offset);
    EXPECT_EQ(0u, diag.available);
    EXPECT_EQ(1u, diag.required);
    EXPECT_EQ(result::nesting, reader.skip(&diag));
    EXPECT_EQ(4u, diag.offset);
    EXPECT_EQ(2u, reader.position());
    EXPECT_EQ(1u, reader.depth());
}

TEST(Ber, DocumentRejectsAnIndefiniteSourceUntilFormsCanBeStored)
{
    const std::uint8_t wire[] = {0x30, 0x80, 0, 0};
    format descriptor;
    ASSERT_EQ(result::ok, descriptor.init_ber());
    opentlv_document_format_options_t options{
        descriptor.native(), {}, nullptr, 1, 2, 20, OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
    read_frame frame;
    document tree;
    EXPECT_EQ(result::unsupported, document::parse(options, {wire, sizeof wire}, &frame, 1, tree));
    const std::uint8_t incomplete[] = {0x30, 2, 4};
    EXPECT_EQ(result::truncated,
              document::parse(options, {incomplete, sizeof incomplete}, &frame, 1, tree));
}

TEST(Ber, DocumentEditGrowsParentLengthAndPreservesSourceSpan)
{
    bytes wire{0x30, 0x7f, 0x04, 0x7d};
    wire.resize(129, 0xaa);
    format ber;
    ASSERT_EQ(result::ok, ber.init_ber());
    opentlv_document_format_options_t options{
        ber.native(), {}, nullptr, 1, 2, 131, OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
    read_frame input_frame;
    document tree;
    ASSERT_EQ(result::ok,
              document::parse(options, {wire.data(), wire.size()}, &input_frame, 1, tree));
    document_node root, child;
    ASSERT_EQ(result::ok, tree.first_child({}, root));
    ASSERT_EQ(result::ok, tree.first_child(root, child));
    const uint8_t id = 4;
    bytes payload(127, 0xbb);
    element_view leaf{{&id, 1}, {payload.data(), 127}};
    EXPECT_EQ(result::limit, tree.replace(child, leaf));
    uint64_t revision;
    ASSERT_EQ(result::ok, tree.revision(revision));
    EXPECT_EQ(0u, revision);
    leaf.value.size = 126;
    ASSERT_EQ(result::ok, tree.replace(child, leaf));
    std::size_t size = 0;
    ASSERT_EQ(result::ok, tree.measure({}, &ber, nullptr, size));
    EXPECT_EQ(131u, size);
    opentlv_document_source_span_t source{};
    ASSERT_EQ(result::ok, tree.source_span(root, source));
    EXPECT_TRUE(source.present);
    EXPECT_EQ(0u, source.location.offset);
    EXPECT_EQ(129u, source.location.size);
    write_frame frame;
    opentlv_document_workspace_t workspace{nullptr, 0, nullptr, 0, &frame, 1};
    bytes output(size, 0xcc);
    const auto before = output;
    EXPECT_EQ(result::buffer_too_short,
              tree.encode({}, nullptr, {output.data(), size - 1}, &workspace, size));
    EXPECT_EQ(before, output);
    ASSERT_EQ(result::ok,
              tree.encode({}, nullptr, {output.data(), output.size()}, &workspace, size));
    bytes expected{0x30, 0x81, 0x80, 0x04, 0x7e};
    expected.resize(131, 0xbb);
    EXPECT_EQ(expected, output);
}
} // namespace
