// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.hpp>
#include <opentlv/io/format_io.hpp>
#include <gtest/gtest.h>
#include <vector>

namespace {
using namespace opentlv;

TEST(BerStream, FlatResumesAtEveryByteAndPublishesExactRanges)
{
    const std::uint8_t wire[] = {0x30, 0x80, 4, 2, 0, 0, 0, 0, 5, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    read_frame scratch[1];
    format_reader reader;
    ASSERT_EQ(result::ok, reader.init(descriptor, {wire, 0}, scratch, 1));
    decoded item{};
    item.framing.extent = 99;
    format_diagnostic diag{};
    EXPECT_EQ(result::end, reader.next(item, &diag));
    for (std::size_t n = 1; n < 8; ++n) {
        ASSERT_EQ(result::ok, reader.extend(n));
        ASSERT_EQ(result::truncated, reader.next(item, &diag)) << n;
        EXPECT_EQ(0u, reader.position());
        EXPECT_EQ(99u, item.framing.extent);
        if (n == 6 || n == 7) {
            EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_TRAILER, diag.field);
            EXPECT_EQ(6u, diag.offset);
            EXPECT_EQ(2u, diag.required);
            EXPECT_EQ(n - 6, diag.available);
        }
    }
    ASSERT_EQ(result::ok, reader.extend(sizeof wire));
    EXPECT_EQ(result::invalid_arg, reader.extend(7));
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(form::indefinite, item.form);
    EXPECT_EQ(2u, item.framing.value_begin);
    EXPECT_EQ(6u, item.framing.value_end);
    EXPECT_EQ(8u, item.framing.extent);
    EXPECT_EQ(wire + 1, item.length.data);
    EXPECT_EQ(wire + 2, item.element.value.data);
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(form::definite, item.form);
    EXPECT_EQ(wire + 8, item.element.tag.data);
    EXPECT_EQ(result::end, reader.next(item));
    ASSERT_EQ(result::ok, descriptor.decode({wire, sizeof wire}, item, scratch, 1));
    EXPECT_EQ(8u, item.framing.extent);
    EXPECT_EQ(result::depth, descriptor.decode({wire, sizeof wire}, item));
}

TEST(BerStream, RestartsDeepIndefiniteScanAfterDepthFailure)
{
    constexpr std::size_t depth = 4096;
    std::vector<uint8_t> wire(depth * 4, 0);
    for (std::size_t i = 0; i < depth; ++i) {
        wire[2 * i] = 0x30;
        wire[2 * i + 1] = 0x80;
    }
    std::vector<read_frame> frames(depth);
    auto limits = opentlv_ber_default_limits();
    format descriptor;
    format_reader reader;
    decoded item{};
    item.framing.extent = 99;
    for (const bool limit_policy : {true, false}) {
        limits.max_depth = limit_policy ? depth - 1 : depth;
        ASSERT_EQ(result::ok, ber::init(descriptor, limits));
        ASSERT_EQ(result::ok, reader.init(descriptor, {wire.data(), wire.size()}, frames.data(),
                                          limit_policy ? depth : depth - 1));
        for (int attempt = 0; attempt < 2; ++attempt) {
            ASSERT_EQ(result::depth, reader.next(item));
            EXPECT_EQ(0u, reader.position());
            EXPECT_EQ(99u, item.framing.extent);
        }
    }
    ASSERT_EQ(result::ok,
              reader.init(descriptor, {wire.data(), wire.size() - 1}, frames.data(), depth));
    ASSERT_EQ(result::truncated, reader.next(item));
    EXPECT_EQ(0u, reader.position());
    ASSERT_EQ(result::ok, reader.extend(wire.size()));
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(wire.size(), item.framing.extent);
    EXPECT_EQ(result::end, reader.next(item));
}

TEST(BerStream, SkipValidatesMixedDescendantsBeforeCommitting)
{
    const std::uint8_t wire[] = {0x30, 8, 0x30, 0x80, 0x30, 0, 4, 0, 0, 0, 5, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    read_frame frames[3], scratch[3];
    format_tree_reader reader;
    ASSERT_EQ(result::ok, reader.init(descriptor, {wire, 2}, frames, 3, scratch, 3));
    event e;
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(event_kind::begin, e.kind);
    const auto header = reader.observation();
    EXPECT_EQ(10u, header.framing.value_end);
    EXPECT_EQ(nullptr, e.element.value.data);
    for (std::size_t n = 2; n < 10; ++n) {
        ASSERT_EQ(result::ok, reader.extend(n));
        ASSERT_EQ(result::truncated, reader.skip()) << n;
        EXPECT_EQ(2u, reader.position());
        EXPECT_EQ(1u, reader.depth());
        EXPECT_EQ(header.element.tag.data, reader.observation().element.tag.data);
    }
    ASSERT_EQ(result::ok, reader.extend(sizeof wire));
    ASSERT_EQ(result::ok, reader.skip());
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(event_kind::end, e.kind);
    EXPECT_EQ(0u, e.offset);
    EXPECT_EQ(8u, e.element.value.size);
    EXPECT_EQ(10u, reader.observation().framing.extent);
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(10u, e.offset);
}

TEST(BerStream, IndefiniteEndRepeatsBeginAndPreservesPrimitiveZeros)
{
    const std::uint8_t wire[] = {0x30, 0x80, 4, 2, 0, 0, 0, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    read_frame frame;
    format_tree_reader reader;
    ASSERT_EQ(result::ok, reader.init(descriptor, {wire, 2}, &frame, 1));
    event e;
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(form::indefinite, reader.observation().form);
    ASSERT_EQ(result::ok, reader.extend(7));
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(wire + 4, e.element.value.data);
    EXPECT_EQ(2u, e.element.value.size);
    ASSERT_EQ(result::truncated, reader.next(e));
    EXPECT_EQ(event_kind::element, e.kind);
    EXPECT_EQ(6u, reader.position());
    ASSERT_EQ(result::ok, reader.extend(8));
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(event_kind::end, e.kind);
    EXPECT_EQ(0u, e.depth);
    EXPECT_EQ(0u, e.offset);
    EXPECT_EQ(wire, e.element.tag.data);
    EXPECT_EQ(6u, reader.observation().framing.value_end);
    EXPECT_EQ(8u, reader.observation().framing.extent);
}

TEST(BerStream, PhysicalShortageAndEnclosingBoundsHaveDistinctDiagnostics)
{
    struct sample {
        std::vector<std::uint8_t> bytes;
        std::size_t events;
        result error;
        opentlv_diagnostic_field_t field;
        std::size_t offset, required, available;
    };
    const auto trailer = OPENTLV_DIAGNOSTIC_FIELD_TRAILER;
    const auto length = OPENTLV_DIAGNOSTIC_FIELD_LENGTH;
    const auto tag = OPENTLV_DIAGNOSTIC_FIELD_TAG;
    const sample cases[] = {{{0, 0}, 0, result::malformed, tag, 0, 0, 2},
                            {{0x30, 2, 0, 0}, 1, result::malformed, tag, 2, 0, 2},
                            {{0x30, 0x80, 0, 1}, 1, result::malformed, trailer, 2, 0, 2},
                            {{0x30, 0x80}, 1, result::truncated, trailer, 2, 2, 0},
                            {{0x30, 0x80, 0}, 1, result::truncated, trailer, 2, 2, 1},
                            {{0x30, 2, 0x30, 0x80, 0, 0}, 2, result::nesting, trailer, 4, 2, 0},
                            {{0x30, 3, 0x30, 0x80, 0, 0}, 2, result::nesting, trailer, 4, 2, 1},
                            {{0x30, 3, 4, 0x83}, 1, result::nesting, length, 3, 4, 1},
                            {{0x30, 6, 4, 0x83}, 1, result::truncated, length, 3, 4, 1},
                            {{0x30, 1, 0x1f}, 1, result::nesting, tag, 2, 0, 1},
                            {{0x30, 2, 0x1f}, 1, result::truncated, tag, 2, 0, 1}};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    for (const auto &s : cases) {
        read_frame frames[2];
        format_tree_reader reader;
        ASSERT_EQ(result::ok, reader.init(descriptor, {s.bytes.data(), s.bytes.size()}, frames, 2));
        event e;
        for (std::size_t n = 0; n < s.events; ++n) {
            ASSERT_EQ(result::ok, reader.next(e));
        }
        format_diagnostic diag;
        EXPECT_EQ(s.error, reader.next(e, &diag));
        EXPECT_EQ(s.field, diag.field);
        EXPECT_EQ(s.offset, diag.offset);
        EXPECT_EQ(s.required != 0, diag.has_required != 0);
        EXPECT_EQ(s.required, diag.required);
        EXPECT_EQ(s.available, diag.available);
    }
}

TEST(BerStream, LimitsAreOwnedAndIndefiniteContentIncludesChildTrailers)
{
    format descriptor;
    auto limits = opentlv_ber_default_limits();
    limits.max_value_octets = 3;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    const auto copy = descriptor;
    const std::uint8_t wire[] = {0x30, 0x80, 0x30, 0x80, 0, 0, 0, 0};
    read_frame scratch[2];
    decoded item;
    format_diagnostic diag;
    EXPECT_EQ(result::limit, copy.decode({wire, sizeof wire}, item, scratch, 2, &diag));
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_TRAILER, diag.field);
    EXPECT_EQ(4u, diag.offset);
    limits.max_value_octets = 4;
    limits.max_depth = 1;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    EXPECT_EQ(result::depth, descriptor.decode({wire, sizeof wire}, item, scratch, 2));
    limits.max_depth = 2;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    EXPECT_EQ(result::depth, descriptor.decode({wire, sizeof wire}, item, scratch, 1));
    ASSERT_EQ(result::ok, descriptor.decode({wire, sizeof wire}, item, scratch, 2));
    EXPECT_EQ(4u, item.element.value.size);
}

TEST(BerStream, FlatJumpsOverOpaqueDefiniteBodiesWhileSkipChecksThem)
{
    const std::uint8_t wire[] = {0x30, 0x80, 0x30, 2, 0, 0, 0, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    read_frame frames[2], scratch[2];
    decoded item;
    ASSERT_EQ(result::ok, descriptor.decode({wire, sizeof wire}, item, scratch, 1));
    format_tree_reader reader;
    ASSERT_EQ(result::ok, reader.init(descriptor, {wire, sizeof wire}, frames, 2, scratch, 2));
    event e;
    ASSERT_EQ(result::ok, reader.next(e));
    format_diagnostic diag;
    EXPECT_EQ(result::malformed, reader.skip(&diag));
    EXPECT_EQ(4u, diag.offset);
    EXPECT_EQ(2u, reader.position());
    ASSERT_EQ(result::ok, reader.next(e));
    EXPECT_EQ(2u, e.offset);
    EXPECT_EQ(result::malformed, reader.next(e, &diag));
}
TEST(BerStream, ResumesLongFieldsAndPayloadAtEverySplit)
{
    auto limits = opentlv_ber_default_limits();
    limits.max_tag_octets = 256;
    std::vector<std::uint8_t> wire{0x9f};
    wire.insert(wire.end(), 254, 0x81);
    wire.insert(wire.end(), {0, 0xfe});
    wire.insert(wire.end(), 125, 0);
    wire.insert(wire.end(), {2, 0xaa, 0xbb});
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    format_reader reader;
    ASSERT_EQ(result::ok, reader.init(descriptor, {wire.data(), 1}));
    decoded item;
    format_diagnostic diag;
    for (std::size_t n = 1; n < wire.size(); ++n) {
        ASSERT_EQ(result::ok, reader.extend(n));
        ASSERT_EQ(result::truncated, reader.next(item, &diag));
        if (n < 256) {
            EXPECT_FALSE(diag.has_required);
            EXPECT_EQ(0u, diag.offset);
        } else if (n < 383) {
            EXPECT_EQ(n == 256 ? 1u : 127u, diag.required);
            EXPECT_EQ(256u, diag.offset);
        } else {
            EXPECT_EQ(383u, diag.offset);
            EXPECT_EQ(2u, diag.required);
        }
    }
    ASSERT_EQ(result::ok, reader.extend(wire.size()));
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(256u, item.element.tag.size);
    EXPECT_EQ(127u, item.length.size);
}

TEST(BerStream, DistinguishesCountExtentAndConfiguredLimits)
{
    auto limits = opentlv_ber_default_limits();
    limits.max_value_octets = 2;
    limits.max_tag_octets = 1;
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    decoded item;
    format_diagnostic diag;
    read_frame scratch;
    const std::uint8_t huge[] = {4, 0x88, 255, 255, 255, 255, 255, 255, 255, 255};
    EXPECT_EQ(result::overflow, descriptor.decode({huge, sizeof huge}, item, &diag));
    EXPECT_EQ(result::overflow, descriptor.decode({huge, sizeof huge}, item, &scratch, 1, &diag));
    EXPECT_EQ(10u, diag.offset);
    const std::uint8_t over[] = {4, 3};
    EXPECT_EQ(result::limit, descriptor.decode({over, sizeof over}, item, &diag));
    EXPECT_EQ(result::limit, descriptor.decode({over, sizeof over}, item, &scratch, 1, &diag));
    EXPECT_FALSE(diag.has_required);
    const std::uint8_t child[] = {0x30, 0x80, 4, 1, 1, 0, 0};
    EXPECT_EQ(result::limit, descriptor.decode({child, sizeof child}, item, &scratch, 1));
    measurement sizes{};
    EXPECT_EQ(result::limit, descriptor.measure({over, 1}, 3, sizes));
    const std::uint8_t id[] = {0x9f, 0x1f};
    kind role;
    EXPECT_EQ(result::limit, descriptor.classify({id, sizeof id}, role));
    if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t)) {
        const std::uint8_t count[] = {4, 0x85, 1, 0, 0, 0, 0};
        ASSERT_EQ(result::ok, ber::init(descriptor));
        EXPECT_EQ(result::native_size, descriptor.decode({count, sizeof count}, item));
        EXPECT_EQ(result::native_size, descriptor.decode({count, sizeof count}, item, &scratch, 1));
    }
}

TEST(BerStream, ValidatesWorkspaceAndPreservesEventOnPolicyFailure)
{
    const std::uint8_t wire[] = {0x30, 0x80, 4, 0, 0, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const auto &native = descriptor.native();
    opentlv_event_t e{};
    e.offset = 53;
    opentlv_decoded_t item{};
    opentlv_scan_t scan{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_scan_event(nullptr, wire, 2, &scan, nullptr, 0, &e, &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_scan_event(&native, wire, 2, nullptr, nullptr, 0, &e, &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_scan_event(&native, wire, 2, &scan, nullptr, 0, &e, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_scan_event(&native, wire, 2, &scan, nullptr, 0,
                                                              nullptr, &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_scan_event(&native, nullptr, 2, &scan, nullptr,
                                                              0, &e, &item, nullptr));
    scan.capacity = 1;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_scan_event(&native, wire, 2, &scan, nullptr, 0, &e, &item, nullptr));
    read_frame frame;
    scan.frames = &frame;
    scan.depth = 2;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_format_scan_event(&native, wire, 2, &scan, nullptr, 0, &e, &item, nullptr));
    scan.depth = 0;
    scan.pos = 7;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_format_scan_event(&native, wire, 2, &scan, nullptr, 0, &e, &item, nullptr));
    scan.pos = 0;
    opentlv_format_t blank{};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_format_scan_event(&blank, wire, 2, &scan, nullptr, 0, &e, &item, nullptr));
    EXPECT_EQ(OPENTLV_END, opentlv_format_scan_event(&native, nullptr, 0, &scan, nullptr, 0, &e,
                                                     &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_decode_with_workspace(nullptr, wire, 2, nullptr, 0, &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_decode_with_workspace(&native, wire, 2, nullptr, 0, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_decode_with_workspace(&native, wire, 2, nullptr, 1, &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_format_decode_with_workspace(&blank, wire, 2, nullptr, 0, &item, nullptr));
    auto limits = opentlv_ber_default_limits();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_init_ber(&blank, nullptr));
    limits.max_tag_octets = 0;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_init_ber(&blank, &limits));
    EXPECT_EQ(result::invalid_arg, ber::init(descriptor, limits));
    EXPECT_EQ(ber::default_limits().max_tag_octets, descriptor.native().limits.max_tag_octets);
    const opentlv_classifier_t fail = {
        [](void *, const opentlv_tag_t *, opentlv_kind_t *) { return OPENTLV_ERR_LIMIT; }, nullptr};
    const opentlv_classifier_t primitive = {[](void *, const opentlv_tag_t *, opentlv_kind_t *out) {
                                                *out = OPENTLV_KIND_PRIMITIVE;
                                                return OPENTLV_OK;
                                            },
                                            nullptr};
    EXPECT_EQ(OPENTLV_ERR_LIMIT,
              opentlv_format_scan_event(&native, wire, 2, &scan, &fail, 0, &e, &item, nullptr));
    EXPECT_EQ(
        OPENTLV_ERR_INVALID_ARG,
        opentlv_format_scan_event(&native, wire, 2, &scan, &primitive, 0, &e, &item, nullptr));
    EXPECT_EQ(53u, e.offset);
    scan = {};
    EXPECT_EQ(OPENTLV_OK, opentlv_format_scan_event(&native, wire + 2, 2, &scan, &primitive, 0, &e,
                                                    &item, nullptr));
}

TEST(BerStream, CursorsRejectMissingStorageAndDecreasingPrefixes)
{
    const std::uint8_t wire[] = {0x30, 0x80, 0x30, 0, 0, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const auto &f = descriptor.native();
    opentlv_format_reader_t flat{};
    opentlv_format_tree_reader_t tree{};
    read_frame active[2], scratch[2];
    opentlv_event_t e;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_reader_init_workspace(&flat, wire, 1, &f, nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_reader_init_workspace(nullptr, wire, 1, &f, scratch, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_init_workspace(
                                        &tree, wire, 1, &f, nullptr, active, 1, nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_init_workspace(
                                        nullptr, wire, 1, &f, nullptr, active, 1, scratch, 1));
    EXPECT_EQ(OPENTLV_OK, opentlv_format_reader_init_workspace(&flat, nullptr, 0, &f, nullptr, 0));
    EXPECT_EQ(OPENTLV_OK, opentlv_format_tree_reader_init_workspace(&tree, wire, 1, &f, nullptr,
                                                                    active, 2, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_extend(nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_reader_extend(&flat, 1));
    EXPECT_EQ(OPENTLV_OK, opentlv_format_reader_extend(&flat, 0));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_reader_init(&flat, wire, 2, &f));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_reader_next(&flat, nullptr, nullptr));
    ASSERT_EQ(OPENTLV_OK,
              opentlv_format_tree_reader_init(&tree, wire, sizeof wire, &f, nullptr, active, 1));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_next(&tree, &e, nullptr));
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_format_tree_reader_skip(&tree));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_init_workspace(
                              &tree, wire, sizeof wire, &f, nullptr, active, 1, scratch, 2));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_next(&tree, &e, nullptr));
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_format_tree_reader_skip(&tree));
    auto limits = opentlv_ber_default_limits();
    limits.max_depth = 1;
    ASSERT_EQ(result::ok, ber::init(descriptor, limits));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_init_workspace(
                              &tree, wire, sizeof wire, &f, nullptr, active, 2, scratch, 2));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_next(&tree, &e, nullptr));
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_format_tree_reader_skip(&tree));
}

void expect_same_diagnostic(const opentlv_format_diagnostic_t &reference,
                            const opentlv_format_diagnostic_t &diag)
{
    EXPECT_EQ(reference.result, diag.result);
    EXPECT_EQ(reference.field, diag.field);
    EXPECT_EQ(reference.has_offset, diag.has_offset);
    EXPECT_EQ(reference.offset, diag.offset);
    EXPECT_EQ(reference.has_required, diag.has_required);
    EXPECT_EQ(reference.required, diag.required);
    EXPECT_EQ(reference.has_available, diag.has_available);
    EXPECT_EQ(reference.available, diag.available);
}

TEST(BerStream, CompleteDefiniteReadMatchesWorkspaceAtEveryPrefix)
{
    // Constructed high tag, padded count, two opaque content bytes, then an adjacent root.
    const std::uint8_t wire[] = {0xbf, 0x81, 0, 0x82, 0, 2, 0xff, 0xff, 5, 0};
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const auto &native = descriptor.native();
    read_frame scratch;
    for (std::size_t n = 0; n <= sizeof wire; ++n) {
        SCOPED_TRACE(n);
        opentlv_decoded_t direct{}, scanned{};
        direct.framing.extent = 99;
        opentlv_format_diagnostic_t diag{}, reference{};
        const auto expected = opentlv_format_decode_with_workspace(&native, wire, n, &scratch, 1,
                                                                   &scanned, &reference);
        ASSERT_EQ(expected, opentlv_format_decode(&native, wire, n, &direct, &diag));
        expect_same_diagnostic(reference, diag);
        if (n < 8) {
            EXPECT_EQ(n ? OPENTLV_ERR_TRUNCATED : OPENTLV_END, expected);
            EXPECT_EQ(99u, direct.framing.extent);
        } else {
            ASSERT_EQ(OPENTLV_OK, expected);
            EXPECT_EQ(8u, direct.framing.extent);
            EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, direct.framing.kind);
            EXPECT_EQ(OPENTLV_FORM_DEFINITE, direct.form);
            EXPECT_EQ(wire, direct.element.tag.data);
            EXPECT_EQ(3u, direct.element.tag.size);
            EXPECT_EQ(wire + 3, direct.length.data);
            EXPECT_EQ(3u, direct.length.size);
            EXPECT_EQ(wire + 6, direct.element.value.data);
            EXPECT_EQ(2u, direct.element.value.size);
        }
    }
}

TEST(BerStream, DefiniteReadMatchesWorkspaceAtLengthLimits)
{
    // Six header bytes leave room for at most 0xfffffff9 value bytes on Win32.
    const auto native_extent_error =
        SIZE_MAX == UINT32_MAX ? OPENTLV_ERR_NATIVE_SIZE : OPENTLV_ERR_TRUNCATED;
    struct Case {
        std::vector<std::uint8_t> header;
        std::size_t payload;
        std::uint64_t limit;
        opentlv_result_t expected;
    };
    const Case cases[] = {
        {{4, 127}, 127, 127, OPENTLV_OK},
        {{4, 0x81, 128}, 128, 128, OPENTLV_OK},
        {{4, 0x81, 128}, 128, 127, OPENTLV_ERR_LIMIT},
        {{4, 0x84, 0xff, 0xff, 0xff, 0xf9}, 0, UINT64_MAX, OPENTLV_ERR_TRUNCATED},
        {{4, 0x84, 0xff, 0xff, 0xff, 0xfa}, 0, UINT64_MAX, native_extent_error},
        {{4, 0x85, 1, 0, 0, 0, 0}, 0, UINT64_MAX, native_extent_error},
        {{4, 0x85, 1, 0, 0, 0, 0}, 0, UINT32_MAX, OPENTLV_ERR_LIMIT},
    };
    for (const auto &test : cases) {
        SCOPED_TRACE(::testing::PrintToString(test.header));
        SCOPED_TRACE(test.limit);
        auto limits = opentlv_ber_default_limits();
        limits.max_value_octets = test.limit;
        format descriptor;
        ASSERT_EQ(result::ok, ber::init(descriptor, limits));
        const auto &native = descriptor.native();
        auto wire = test.header;
        wire.resize(wire.size() + test.payload);
        for (std::size_t n = 0; n <= wire.size(); ++n) {
            SCOPED_TRACE(n);
            opentlv_result_t expected = OPENTLV_ERR_TRUNCATED;
            if (n == 0) {
                expected = OPENTLV_END;
            } else if (n == wire.size() ||
                       (n >= test.header.size() && test.expected == OPENTLV_ERR_LIMIT)) {
                expected = test.expected;
            }
            opentlv_decoded_t direct{}, scanned{};
            direct.framing.extent = scanned.framing.extent = 99;
            opentlv_format_diagnostic_t diag{}, reference{};
            read_frame scratch{};
            ASSERT_EQ(expected, opentlv_format_decode_with_workspace(
                                    &native, wire.data(), n, &scratch, 1, &scanned, &reference));
            ASSERT_EQ(expected, opentlv_format_decode(&native, wire.data(), n, &direct, &diag));
            expect_same_diagnostic(reference, diag);
            const auto extent = expected == OPENTLV_OK ? wire.size() : 99u;
            EXPECT_EQ(extent, direct.framing.extent);
            EXPECT_EQ(extent, scanned.framing.extent);
        }
    }
}

TEST(BerStream, DescriptorCallbacksUseOwnedLimits)
{
    format descriptor;
    ASSERT_EQ(result::ok, ber::init(descriptor));
    const auto &f = descriptor.native();
    opentlv_framing_t out{};
    const std::uint8_t wire[] = {5, 0};
    opentlv_format_diagnostic_t diag;
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, f.ops->decode(&f.limits, nullptr, 0, &out, &diag));
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_TAG, diag.field);
    EXPECT_EQ(1u, diag.required);
    EXPECT_EQ(0u, diag.available);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, f.ops->decode(nullptr, wire, 2, &out, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, f.ops->decode(&f.limits, nullptr, 2, &out, nullptr));
    auto invalid_limits = f.limits;
    invalid_limits.max_tag_octets = 0;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, f.ops->decode(&invalid_limits, wire, 2, &out, nullptr));
    EXPECT_EQ(OPENTLV_OK, f.ops->decode(&f.limits, wire, 2, &out, nullptr));
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, f.ops->decode(&f.limits, wire, 1, &out, nullptr));
    format_writer writer;
    std::uint8_t output[2];
    ASSERT_EQ(result::ok, writer.init(descriptor, {output, 2}));
    EXPECT_EQ(result::ok, writer.write({{wire, 1}, {nullptr, 0}}));
    format_tree_writer structural;
    ASSERT_EQ(result::ok, structural.init(descriptor, {output, 2}, nullptr, 0));
    event e{event_kind::element, 0, 0, {{wire, 1}, {nullptr, 0}}};
    EXPECT_EQ(result::ok, structural.write(e));
}
} // namespace
