#include <opentlv/core/format.hpp>
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <initializer_list>

namespace {
using opentlv::format_capability;
using opentlv::result;

constexpr auto operations = format_capability::decode | format_capability::classify |
                            format_capability::measure | format_capability::emit;

struct Policy {
    result validation = result::ok;
    result decoding = result::ok;
    result classification = result::ok;
    result emission = result::ok;
    opentlv::kind role = opentlv::kind::constructed;
    opentlv::framing layout{5, 3, 4, 1, 1, 2, 1, 1, OPENTLV_KIND_CONSTRUCTED};
    opentlv::measurement sizes{3, 1, 1};
    opentlv::format_diagnostic details{};
    std::size_t lead = 3, tail = 1;

    result validate() const noexcept { return validation; }
    result decode(opentlv::byte_view, opentlv::framing &out,
                  opentlv::format_diagnostic *diag) const noexcept
    {
        out = layout;
        if (diag)
            *diag = details;
        return decoding;
    }
    result classify(opentlv::tag_view, opentlv::kind &out) const noexcept
    {
        out = role;
        return classification;
    }
    result measure(opentlv::tag_view, opentlv::logical_size, std::optional<opentlv::kind>,
                   opentlv::measurement &out) const noexcept
    {
        out = sizes;
        return result::ok;
    }
    result emit(opentlv::tag_view tag, std::optional<opentlv::kind>, const opentlv::measurement &,
                opentlv::mutable_byte_view prefix, opentlv::mutable_byte_view trailer,
                std::size_t &prefix_written, std::size_t &trailer_written) const noexcept
    {
        if (emission != result::ok)
            return emission;
        if (prefix.size != 3 || trailer.size != 1)
            return result::invalid_arg;
        prefix.data[0] = 0xfe;
        prefix.data[1] = tag.data[0];
        prefix.data[2] = 1;
        trailer.data[0] = 0xff;
        prefix_written = lead;
        trailer_written = tail;
        return result::ok;
    }
};

TEST(GenericFormat, ValidatesCapabilitiesAndPreservesPreviousDescriptor)
{
    const opentlv_fixed_format_t fixed{{3}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};
    opentlv_format_t format{};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&format, &fixed));
    const auto original = format.ops;
    opentlv_format_ops_t ops{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_init(&format, 0, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_init(&format, 0, &ops, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_init(&format, 1, &ops, nullptr));
    ops.decode = [](const void *, const uint8_t *, size_t, opentlv_framing_t *,
                    opentlv_format_diagnostic_t *) { return OPENTLV_ERR_MALFORMED; };
    for (unsigned flags : {0u, 257u, 129u, 33u, 65u, 2u}) {
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_init(&format, flags, &ops, nullptr));
    }
    EXPECT_EQ(original, format.ops);
    EXPECT_EQ(OPENTLV_OK,
              opentlv_format_init(&format, OPENTLV_FORMAT_CAPABILITY_DECODE, &ops, nullptr));
    uint8_t wire = 0xaa;
    const opentlv_element_t element{{&wire, 1}, {}};
    std::size_t written = 91;
    EXPECT_EQ(OPENTLV_ERR_UNSUPPORTED,
              opentlv_format_encode(&format, &element, nullptr, &wire, 1, &written, nullptr));
    EXPECT_EQ(91u, written);
    EXPECT_EQ(0xaau, wire);

    Policy policy;
    opentlv::format handle;
    ASSERT_EQ(result::ok, handle.init<operations>(policy));
    policy.validation = result::end;
    EXPECT_EQ(result::callback, handle.init<format_capability::decode>(policy));
    EXPECT_TRUE(handle.supports(operations));
    policy.validation = result::invalid_arg;
    EXPECT_EQ(result::invalid_arg, handle.init<operations>(policy));
}

TEST(GenericFormat, CopiedOperationsUseTheCustomValidationBoundary)
{
    const opentlv_fixed_format_t fixed{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_format_t builtin{}, custom{};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&builtin, &fixed));
    auto ops = *builtin.ops;
    const unsigned flags = OPENTLV_FORMAT_CAPABILITY_DECODE | OPENTLV_FORMAT_CAPABILITY_MEASURE |
                           OPENTLV_FORMAT_CAPABILITY_EMIT;
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init(&custom, flags, &ops, &fixed));
    const uint8_t bytes[]{0x81, 1, 0x7f};
    opentlv_decoded_t item{};
    opentlv_format_diagnostic_t diag{};
    ASSERT_EQ(OPENTLV_ERR_TRUNCATED, opentlv_format_decode(&custom, bytes, 2, &item, &diag));
    EXPECT_EQ(1, diag.has_required);
    EXPECT_EQ(1u, diag.required);
    ASSERT_EQ(OPENTLV_OK, opentlv_format_decode(&custom, bytes, 3, &item, &diag));
    EXPECT_EQ(0, item.framing.has_kind);
    uint8_t output[sizeof bytes]{};
    size_t written = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_format_encode(&custom, &item.element, nullptr, output,
                                                sizeof output, &written, &diag));
    EXPECT_EQ(sizeof bytes, written);
    EXPECT_TRUE(std::equal(output, output + sizeof output, bytes));

    auto rejecting = ops;
    rejecting.measure = [](const void *, const opentlv_tag_t *, opentlv_size_t,
                           const opentlv_kind_t *, opentlv_measurement_t *) { return OPENTLV_END; };
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init(&custom, flags, &rejecting, &fixed));
    opentlv_measurement_t sizes{4, 5, 6};
    EXPECT_EQ(OPENTLV_ERR_CALLBACK,
              opentlv_format_measure(&custom, &item.element.tag, 1, nullptr, &sizes));
    EXPECT_EQ(4u, sizes.prefix);
    EXPECT_EQ(5u, sizes.value);
    EXPECT_EQ(6u, sizes.trailer);
}

TEST(GenericFormat, RejectsIncoherentStructuralPromises)
{
    using cap = opentlv::format_capability;
    Policy policy;
    opentlv::format format;
    EXPECT_EQ(result::invalid_arg, format.init<cap::emit>(policy));
    EXPECT_EQ(result::invalid_arg, format.init<cap::measure | cap::measured_begin>(policy));
    EXPECT_EQ(result::invalid_arg,
              format.init<cap::emit | cap::measure | cap::unmeasured_begin>(policy));
    EXPECT_EQ(result::invalid_arg, format.init<cap::measure | cap::structural_read>(policy));
    EXPECT_EQ(result::invalid_arg,
              format.init<cap::emit | cap::measure | cap::size_preserving>(policy));
    EXPECT_EQ(result::ok, format.init<cap::decode | cap::structural_read>(policy));
    constexpr auto custom =
        operations | cap::measured_begin | cap::size_preserving | cap::structural_read;
    EXPECT_EQ(result::invalid_arg, format.init<custom | cap::unmeasured_begin>(policy));
    EXPECT_TRUE(format.supports(cap::structural_read));
    EXPECT_FALSE(format.supports(cap::emit));
    ASSERT_EQ(result::ok, format.init<custom>(policy));
    EXPECT_TRUE(format.supports(custom));
    EXPECT_FALSE(format.supports(cap::unmeasured_begin));
    ASSERT_EQ(result::ok, format.init({{1}, {1, opentlv::byte_order::big_endian}}));
    EXPECT_TRUE(format.supports(cap::measured_begin | cap::unmeasured_begin));
}

TEST(GenericFormat, ChecksArgumentsAndDecodesAnEmptyValueAtAKnownPosition)
{
    opentlv_format_t format{};
    opentlv_decoded_t decoded{};
    opentlv_format_diagnostic_t diag{};
    const std::uint8_t wire[]{0, 0x80, 0};
    const opentlv_fixed_format_t fixed{{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_decode(&format, wire, 3, &decoded, &diag));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_init_fixed(nullptr, &fixed));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_init_fixed(&format, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&format, &fixed));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_decode(&format, nullptr, 3, &decoded, &diag));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_decode(&format, wire, 3, nullptr, &diag));
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, opentlv_format_decode(&format, wire, 1, &decoded, &diag));
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_TAG, diag.field);
    EXPECT_EQ(2u, diag.required);
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, opentlv_format_decode(&format, wire, 2, &decoded, &diag));
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_LENGTH, diag.field);
    EXPECT_EQ(2u, diag.offset);
    ASSERT_EQ(OPENTLV_OK, opentlv_format_decode(&format, wire, 3, &decoded, &diag));
    EXPECT_EQ(wire + 3, decoded.element.value.data);
    EXPECT_EQ(0u, decoded.element.value.size);
    EXPECT_EQ(3u, decoded.framing.extent);
    EXPECT_EQ(OPENTLV_END, opentlv_format_decode(&format, nullptr, 0, &decoded, &diag));
    EXPECT_EQ(3u, decoded.framing.extent);
    EXPECT_EQ(OPENTLV_END, diag.result);
}

TEST(GenericFormat, BoundsTagLengthValueAndTrailerBeforePublication)
{
    const std::uint8_t wire[]{0xfe, 0, 1, 0xaa, 0xff, 0xbb};
    Policy policy;
    opentlv::format format;
    ASSERT_EQ(result::ok, format.init<operations>(policy));
    opentlv::decoded out;
    ASSERT_EQ(result::ok, format.decode({wire, sizeof wire}, out));
    EXPECT_EQ(5u, out.framing.extent);
    EXPECT_EQ(wire + 1, out.element.tag.data);
    EXPECT_EQ(wire + 2, out.length.data);
    EXPECT_EQ(wire + 3, out.element.value.data);
    EXPECT_EQ(1u, out.element.value.size);
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, out.framing.kind);
    const auto valid = policy.layout;
    for (const auto &bad : std::initializer_list<opentlv::framing>{
             {0, 3, 4, 1, 1, 2, 1, 1, OPENTLV_KIND_CONSTRUCTED},
             {7, 3, 4, 1, 1, 2, 1, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 6, 1, 1, 2, 1, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 4, 3, 1, 1, 2, 1, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, 1, 0, 2, 1, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, SIZE_MAX, 2, 0, 0, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, 1, 1, 1, 1, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, 1, 1, 2, SIZE_MAX, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, 1, 1, 2, 0, 1, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, 1, 1, 2, 1, 0, OPENTLV_KIND_CONSTRUCTED},
             {5, 3, 4, 1, 1, 2, 1, 1, OPENTLV_KIND_PRIMITIVE}}) {
        policy.layout = bad;
        EXPECT_EQ(result::callback, format.decode({wire, sizeof wire}, out));
        EXPECT_EQ(5u, out.framing.extent);
        EXPECT_EQ(wire + 1, out.element.tag.data);
    }
    policy.layout = valid;
    policy.layout.length_offset = 0;
    ASSERT_EQ(result::ok, format.decode({wire, sizeof wire}, out));
    EXPECT_EQ(wire, out.length.data);
    policy.layout.length_offset = 0;
    policy.layout.length_size = 0;
    ASSERT_EQ(result::ok, format.decode({wire, sizeof wire}, out));
    EXPECT_EQ(nullptr, out.length.data);
    EXPECT_EQ(0u, out.length.size);
    opentlv::kind kind = opentlv::kind::primitive;
    ASSERT_EQ(result::ok, format.classify({wire + 1, 1}, kind));
    EXPECT_EQ(opentlv::kind::constructed, kind);
    policy.classification = result::malformed;
    EXPECT_EQ(result::callback, format.decode({wire, sizeof wire}, out));
    EXPECT_EQ(result::malformed, format.classify({wire, 1}, kind));
    EXPECT_EQ(opentlv::kind::constructed, kind);
    policy.classification = result::ok;
    policy.role = static_cast<opentlv::kind>(-1);
    EXPECT_EQ(result::callback, format.classify({wire, 1}, kind));
    EXPECT_EQ(opentlv::kind::constructed, kind);
}

TEST(GenericFormat, ChecksCallbackStatusAndSliceRelativeDiagnostics)
{
    const std::uint8_t wire[]{0xaa};
    Policy policy;
    opentlv::format format;
    ASSERT_EQ(result::ok, format.init<format_capability::decode>(policy));
    opentlv::decoded out;
    out.framing.extent = 99;
    opentlv::format_diagnostic diag{};
    for (const auto bad : {result::end, static_cast<result>(21), result::buffer_too_short}) {
        policy.decoding = bad;
        EXPECT_EQ(result::callback, format.decode({wire, 1}, out, &diag));
        EXPECT_EQ(OPENTLV_ERR_CALLBACK, diag.result);
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
        EXPECT_EQ(99u, out.framing.extent);
    }
    policy.decoding = result::truncated;
    policy.details = {OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_FRAMING, 1, 0, 1, 1, 0, 0};
    ASSERT_EQ(result::truncated, format.decode({wire, 1}, out, &diag));
    EXPECT_EQ(0, diag.has_required);
    EXPECT_EQ(1, diag.has_available);
    EXPECT_EQ(0u, diag.available);
    EXPECT_EQ(1u, diag.offset);
    policy.details.available = 1;
    EXPECT_EQ(result::callback, format.decode({wire, 1}, out, &diag));
    policy.details.offset = SIZE_MAX;
    EXPECT_EQ(result::callback, format.decode({wire, 1}, out, &diag));
    const auto framing = OPENTLV_DIAGNOSTIC_FIELD_FRAMING;
    const auto none = OPENTLV_DIAGNOSTIC_FIELD_NONE;
    for (const auto &bad : std::initializer_list<opentlv::format_diagnostic>{
             {OPENTLV_OK,
              static_cast<opentlv_diagnostic_field_t>(OPENTLV_DIAGNOSTIC_FIELD_TRAILER + 1), 0, 0,
              0, 0, 0, 0},
             {OPENTLV_OK, framing, 2, 0, 0, 0, 0, 0},
             {OPENTLV_OK, framing, 0, 2, 0, 0, 0, 0},
             {OPENTLV_OK, framing, 0, 0, 2, 0, 0, 0},
             {OPENTLV_OK, none, 1, 0, 0, 0, 0, 0},
             {OPENTLV_OK, none, 0, 1, 0, 0, 0, 0},
             {OPENTLV_OK, none, 0, 0, 1, 0, 0, 0},
             {OPENTLV_OK, framing, 0, 0, 0, 1, 0, 0},
             {OPENTLV_OK, framing, 0, 0, 0, 0, 1, 0},
             {OPENTLV_OK, framing, 0, 0, 0, 0, 0, 1}}) {
        policy.details = bad;
        EXPECT_EQ(result::callback, format.decode({wire, 1}, out, &diag));
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
        EXPECT_EQ(99u, out.framing.extent);
    }
    EXPECT_EQ(result::end, format.decode({}, out, &diag));
    EXPECT_EQ(OPENTLV_END, diag.result);
    EXPECT_EQ(99u, out.framing.extent);
}

TEST(GenericFormat, PreflightsSizesAndChecksBothEmissionCounts)
{
    const std::uint8_t tag[]{0}, value[]{0xaa};
    const opentlv::element_view element{{tag, 1}, {value, 1}};
    Policy policy;
    opentlv::format format;
    ASSERT_EQ(result::ok, format.init<operations>(policy));
    std::array<std::uint8_t, 6> output{};
    const auto original = output;
    std::size_t written = 99;
    opentlv::measurement sizes{71, 72, 73};
    policy.classification = result::limit;
    EXPECT_EQ(result::limit, format.measure(element.tag, 1, sizes));
    policy.classification = result::ok;
    ASSERT_EQ(result::ok, format.measure(element.tag, 1, sizes, opentlv::kind::constructed));
    sizes = {71, 72, 73};
#if SIZE_MAX < UINT64_MAX
    policy.sizes = {UINT64_C(1) + SIZE_MAX, 1, 0};
    EXPECT_EQ(result::native_size, format.encode(element, {}, written));
#endif
    policy.sizes.prefix = 0;
    EXPECT_EQ(result::callback, format.measure(element.tag, 1, sizes));
    policy.sizes = {3, 2, 1};
    EXPECT_EQ(result::callback, format.encode(element, {output.data(), 5}, written));
    policy.sizes = {UINT64_MAX, 1, 0};
    EXPECT_EQ(result::overflow, format.measure(element.tag, 1, sizes));
    policy.sizes = {1, 1, UINT64_MAX};
    EXPECT_EQ(result::overflow, format.measure(element.tag, 1, sizes));
    policy.sizes = {UINT64_MAX - 1, 1, 1};
    EXPECT_EQ(result::overflow, format.encode(element, {output.data(), output.size()}, written));
    EXPECT_EQ(99u, written);
    EXPECT_EQ(original, output);
    EXPECT_EQ(71u, sizes.prefix);
    EXPECT_EQ(72u, sizes.value);
    EXPECT_EQ(73u, sizes.trailer);
    policy.sizes = {3, 1, 1};
    EXPECT_EQ(result::invalid_arg,
              format.encode(element, {output.data(), 5}, written, opentlv::kind::primitive));
    EXPECT_EQ(99u, written);
    opentlv::format_diagnostic diag{};
    EXPECT_EQ(result::buffer_too_short,
              format.encode(element, {output.data(), 4}, written, std::nullopt, &diag));
    EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT, diag.result);
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, diag.field);
    EXPECT_EQ(1, diag.has_offset);
    EXPECT_EQ(0u, diag.offset);
    EXPECT_EQ(5u, diag.required);
    EXPECT_EQ(4u, diag.available);
    EXPECT_EQ(5u, written);
    EXPECT_EQ(original, output);
    written = 99;
    policy.emission = result::malformed;
    EXPECT_EQ(result::callback, format.encode(element, {output.data(), 5}, written));
    EXPECT_EQ(original, output);
    policy.emission = result::ok;
    policy.tail = 0;
    EXPECT_EQ(result::callback, format.encode(element, {output.data(), 5}, written));
    policy.tail = 1;
    policy.lead = 4;
    EXPECT_EQ(result::callback, format.encode(element, {output.data(), 5}, written));
    EXPECT_EQ(99u, written);
    EXPECT_EQ(0, output[3]); /* Payload copy follows successful framing. */
    policy.lead = 3;
    ASSERT_EQ(result::ok, format.encode(element, {output.data(), 5}, written));
    EXPECT_EQ(5u, written);
    EXPECT_EQ((std::array<std::uint8_t, 6>{0xfe, 0, 1, 0xaa, 0xff, 0}), output);
}

TEST(GenericFormat, RejectsInvalidCppKindsBeforeMeasurementOrEmission)
{
    const std::uint8_t tag = 0x11;
    const opentlv::element_view element{{&tag, 1}, {}};
    opentlv::format format;
    ASSERT_EQ(result::ok, format.init({{1}, {1, opentlv::byte_order::big_endian}}));
    for (const auto invalid : {static_cast<opentlv::kind>(-1), static_cast<opentlv::kind>(2)}) {
        opentlv::measurement sizes{7, 8, 9};
        EXPECT_EQ(result::invalid_arg, format.measure(element.tag, 0, sizes, invalid));
        EXPECT_EQ(7u, sizes.prefix);
        EXPECT_EQ(8u, sizes.value);
        EXPECT_EQ(9u, sizes.trailer);

        std::array<std::uint8_t, 2> output{0xaa, 0xbb};
        const auto original = output;
        std::size_t written = 17;
        opentlv::format_diagnostic diag{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_TAG, 1, 1, 1, 3, 4, 5};
        EXPECT_EQ(result::invalid_arg,
                  format.encode(element, {output.data(), output.size()}, written, invalid, &diag));
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, diag.result);
        EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
        EXPECT_EQ(0, diag.has_offset);
        EXPECT_EQ(0, diag.has_required);
        EXPECT_EQ(0, diag.has_available);
        EXPECT_EQ(0u, diag.offset);
        EXPECT_EQ(0u, diag.required);
        EXPECT_EQ(0u, diag.available);
        EXPECT_EQ(result::invalid_arg,
                  format.encode(element, {output.data(), output.size()}, written, invalid));
        EXPECT_EQ(original, output);
        EXPECT_EQ(17u, written);
    }
}

TEST(GenericFormat, FixedDescriptorOwnsWidthsAndMatchesEveryLengthEncoding)
{
    const std::array<std::uint8_t, 9> tag{0, 0x85, 2, 3, 4, 5, 6, 7, 8};
    std::array<std::uint8_t, 258> value{};
    value.back() = 0xaa;
    for (const auto order : {opentlv::byte_order::little_endian, opentlv::byte_order::big_endian}) {
        for (std::size_t width = 1; width <= 8; ++width) {
            opentlv::fixed_format fixed{{tag.size()}, {width, order}};
            opentlv::format format;
            ASSERT_EQ(result::ok, format.init(fixed));
            const auto copy = format;
            ASSERT_EQ(result::ok, format.init({{1}, {1, order}}));
            const auto count = width == 1 ? 2u : value.size();
            const opentlv::element_view element{{tag.data(), tag.size()}, {value.data(), count}};
            std::array<std::uint8_t, 275> output{};
            std::size_t written = 0;
            ASSERT_EQ(result::ok, copy.encode(element, {output.data(), output.size()}, written));
            EXPECT_EQ(tag.size() + width + count, written);
            EXPECT_TRUE(std::equal(tag.begin(), tag.end(), output.begin()));
            for (std::size_t i = 0; i < width; ++i) {
                const auto shift = order == opentlv::byte_order::little_endian ? i : width - 1 - i;
                EXPECT_EQ(
                    static_cast<std::uint8_t>(static_cast<std::uint64_t>(count) >> (8 * shift)),
                    output[tag.size() + i]);
            }
            opentlv::decoded decoded;
            ASSERT_EQ(result::ok, copy.decode({output.data(), written}, decoded));
            EXPECT_EQ(written, decoded.framing.extent);
            EXPECT_EQ(0, decoded.framing.has_kind);
            EXPECT_EQ(output.data() + tag.size(), decoded.length.data);
            EXPECT_EQ(width, decoded.length.size);
            EXPECT_EQ(count, decoded.element.value.size);
            EXPECT_TRUE(
                std::equal(value.begin(), value.begin() + count, decoded.element.value.data));
        }
    }
}

TEST(GenericFormat, FixedLogicalAndNativeLimitsPreserveOutputs)
{
    const std::uint8_t wire[]{0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    opentlv::format format;
    ASSERT_EQ(result::ok, format.init({{1}, {8, opentlv::byte_order::big_endian}}));
    opentlv::decoded decoded;
    opentlv::format_diagnostic diag;
    EXPECT_EQ(result::truncated, format.decode({wire, sizeof wire}, decoded, &diag));
    EXPECT_EQ(UINT64_MAX, diag.required);
    EXPECT_EQ(0u, diag.available);
    EXPECT_EQ(9u, diag.offset);
    opentlv::measurement sizes{};
    EXPECT_EQ(result::ok, format.measure({wire, 1}, UINT64_MAX - 9, sizes));
    EXPECT_EQ(result::overflow, format.measure({wire, 1}, UINT64_MAX - 8, sizes));
    EXPECT_EQ(UINT64_MAX - 9, sizes.value);
#if SIZE_MAX == UINT64_MAX
    std::size_t count = 17;
    EXPECT_EQ(result::overflow,
              format.encode({{wire, 1}, {wire, UINT64_MAX - 8}}, {}, count, std::nullopt, &diag));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, diag.result);
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
    EXPECT_EQ(17u, count);
#endif
    EXPECT_EQ(result::overflow, format.init({{SIZE_MAX}, {1, opentlv::byte_order::big_endian}}));
    EXPECT_EQ(result::invalid_arg, format.init({{0}, {1, opentlv::byte_order::big_endian}}));
    ASSERT_EQ(result::ok, format.init({{1}, {1, opentlv::byte_order::little_endian}}));
    std::size_t written = 32;
    EXPECT_EQ(result::invalid_tag_size, format.encode({{wire, 2}, {nullptr, 3}}, {}, written));
    EXPECT_EQ(result::null_arg, format.encode({{wire, 1}, {nullptr, 256}}, {}, written));
    EXPECT_EQ(result::invalid_length, format.encode({{wire, 1}, {wire, 256}}, {}, written));
    EXPECT_EQ(32u, written);
#if SIZE_MAX < UINT64_MAX
    ASSERT_EQ(result::ok, format.init({{1}, {8, opentlv::byte_order::big_endian}}));
    EXPECT_EQ(result::ok, format.measure({wire, 1}, UINT64_C(1) + SIZE_MAX, sizes));
    EXPECT_EQ(result::native_size,
              format.encode({{wire, 1}, {wire, UINT64_C(1) + SIZE_MAX}}, {}, written));
    EXPECT_EQ(result::overflow, format.encode({{wire, 1}, {wire, SIZE_MAX}}, {}, written));
    EXPECT_EQ(32u, written);
#endif
}
} // namespace
