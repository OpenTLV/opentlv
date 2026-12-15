#include <opentlv/io/format_io.hpp>
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <type_traits>

namespace {
using namespace opentlv;

// A leading marker, one raw tag, a short or extended length, and a checked trailer.
// The decoder accepts an extended length for small values. Emission uses the shortest width.
struct test_format {
    result validate() const noexcept { return result::ok; }
    result classify(tag_view tag, kind &role) const noexcept
    {
        if (tag.size != 1) {
            return result::invalid_tag_size;
        }
        role = (tag.data[0] == 0x20) ? kind::constructed : kind::primitive;
        return result::ok;
    }
    result decode(byte_view input, framing &out, format_diagnostic *diag) const noexcept
    {
        if (input.data[0] != 0xaa) {
            return result::malformed;
        }
        if (input.size < 3) {
            return result::truncated;
        }
        const std::size_t prefix = input.data[2] == 0xff ? 4 : 3;
        if (input.size < prefix) {
            return result::truncated;
        }
        const std::size_t end = prefix + input.data[prefix - 1];
        if (input.size <= end) {
            if (diag) {
                diag->field = OPENTLV_DIAGNOSTIC_FIELD_FRAMING;
                diag->has_offset = 1;
                diag->offset = input.size;
            }
            return result::truncated;
        }
        if (input.data[end] != 0xee) {
            return result::malformed;
        }
        out = {end + 1,
               prefix,
               end,
               1,
               1,
               2,
               prefix - 2,
               1,
               input.data[1] == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE};
        return result::ok;
    }
    result measure(tag_view, logical_size value, std::optional<kind>,
                   measurement &out) const noexcept
    {
        if (value > 255) {
            return result::invalid_length;
        }
        out = {value < 4 ? 3u : 4u, value, 1};
        return result::ok;
    }
    result emit(tag_view tag, std::optional<kind>, const measurement &sizes,
                mutable_byte_view prefix, mutable_byte_view trailer, std::size_t &lead,
                std::size_t &tail) const noexcept
    {
        prefix.data[0] = 0xaa;
        prefix.data[1] = tag.data[0];
        prefix.data[2] = 0xff;
        prefix.data[prefix.size - 1] = static_cast<std::uint8_t>(sizes.value);
        trailer.data[0] = 0xee;
        lead = prefix.size;
        tail = trailer.size;
        return result::ok;
    }
};

constexpr auto capabilities = format_capability::decode | format_capability::classify |
                              format_capability::structural_read | format_capability::measure |
                              format_capability::emit | format_capability::measured_begin;
constexpr test_format trailer_format{};
constexpr std::uint8_t canonical[] = {0xaa, 0x20, 0xff, 4, 0xaa, 1,   0,
                                      0xee, 0xee, 0xaa, 2, 0,    0xee};
constexpr std::uint8_t wide[] = {0xaa, 0x20, 0xff, 5,    0xaa, 1, 0xff,
                                 0,    0xee, 0xee, 0xaa, 2,    0, 0xee};
constexpr std::uint8_t parent_tag = 0x20, child_tag = 1;
constexpr event begin{event_kind::begin, 0, 0, {{&parent_tag, 1}, {}}};
constexpr event leaf{event_kind::element, 0, 0, {{&child_tag, 1}, {}}};
constexpr event end{event_kind::end, 0, 0, {}};
static_assert(std::is_copy_constructible_v<format_reader>);
static_assert(!std::is_move_constructible_v<format_writer>);
static_assert(!std::is_copy_constructible_v<format_tree_reader>);
static_assert(!std::is_move_constructible_v<format_tree_writer>);

TEST(FormatIO, MeasuresNormalizedChildrenAndResumesPastBothTrailers)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init<capabilities>(trailer_format));
    format_tree_reader reader;
    read_frame input_frame{};
    ASSERT_EQ(result::ok, reader.init(settings, {wide, sizeof wide}, &input_frame, 1));
    format_tree_writer writer;
    write_frame output_frame{};
    std::array<std::uint8_t, sizeof canonical> output{};
    ASSERT_EQ(result::ok, writer.init(settings, {output.data(), output.size()}, &output_frame, 1));
    event item;
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(event_kind::begin, item.kind);
    EXPECT_EQ(5u, item.element.value.size);
    measurement child{};
    ASSERT_EQ(result::ok, settings.measure(leaf.element.tag, 0, child, kind::primitive));
    ASSERT_EQ(result::ok, writer.write(item, child.prefix + child.value + child.trailer));
    EXPECT_EQ(4u, writer.position());
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(event_kind::element, item.kind);
    EXPECT_EQ(4u, item.offset);
    ASSERT_EQ(result::ok, writer.write(item));
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(event_kind::end, item.kind);
    EXPECT_EQ(wide + 1, item.element.tag.data);
    EXPECT_EQ(wide + 4, item.element.value.data);
    EXPECT_EQ(10u, reader.position());
    ASSERT_EQ(result::ok, writer.write(item));
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(10u, item.offset);
    ASSERT_EQ(result::ok, writer.write(item));
    EXPECT_EQ(result::end, reader.next(item));
    EXPECT_EQ(result::ok, writer.finish());
    EXPECT_TRUE(std::equal(output.begin(), output.end(), canonical));
}

TEST(FormatIO, TreeReaderBoundsChildrenSkipsAndValidatesCompleteParent)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init<capabilities>(trailer_format));
    format_tree_reader reader;
    event item = leaf;
    read_frame frame{};
    auto input = std::array<std::uint8_t, 10>{0xaa, 0x20, 3, 0xaa, 1, 0, 0xee, 0xaa, 1, 0};
    ASSERT_EQ(result::ok, reader.init(settings, {input.data(), input.size()}, nullptr, 0));
    EXPECT_EQ(result::depth, reader.next(item));
    EXPECT_EQ(event_kind::element, item.kind);
    ASSERT_EQ(result::ok, reader.init(settings, {input.data(), input.size()}, &frame, 1));
    format_diagnostic diag{};
    ASSERT_EQ(result::ok, reader.next(item, &diag));
    EXPECT_FALSE(diag.has_offset);
    EXPECT_EQ(result::nesting, reader.next(item));
    EXPECT_EQ(3u, reader.position());
    EXPECT_EQ(result::nesting, reader.next(item, &diag));
    EXPECT_EQ(OPENTLV_ERR_NESTING, diag.result);
    EXPECT_EQ(6u, diag.offset);
    EXPECT_TRUE(diag.has_offset);
    EXPECT_FALSE(diag.has_required);
    EXPECT_EQ(3u, reader.position());
    EXPECT_EQ(event_kind::begin, item.kind);
    ASSERT_EQ(result::ok, reader.skip());
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(7u, reader.position());
    EXPECT_EQ(result::truncated, reader.next(item, &diag));
    EXPECT_EQ(10u, diag.offset);
    input[6] = 0;
    ASSERT_EQ(result::ok, reader.init(settings, {input.data(), 7}, &frame, 1));
    EXPECT_EQ(result::malformed, reader.next(item));
    EXPECT_EQ(0u, reader.position());
    ASSERT_EQ(result::ok, reader.init(settings, {input.data(), 6}, &frame, 1));
    EXPECT_EQ(result::truncated, reader.next(item));
    EXPECT_EQ(0u, reader.depth());
}

TEST(FormatIO, WriterPreflightsExtentsAndCanRetryFailedEvents)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init<capabilities>(trailer_format));
    std::array<std::uint8_t, 9> output;
    output.fill(0xcc);
    const auto empty = output;
    write_frame frame{};
    format_tree_writer writer;
    ASSERT_EQ(result::ok, writer.init(settings, {output.data(), 8}, &frame, 1));
    format_diagnostic diag{};
    EXPECT_EQ(result::unsupported, writer.write(begin));
    EXPECT_EQ(result::buffer_too_short, writer.write(begin, 4, &diag));
    EXPECT_EQ(9u, diag.required);
    EXPECT_EQ(8u, diag.available);
    EXPECT_EQ(empty, output);
    EXPECT_EQ(0u, writer.depth());
    ASSERT_EQ(result::ok, writer.init(settings, {output.data(), 9}, &frame, 1));
    ASSERT_EQ(result::ok, writer.write(begin, 4));
    const auto open = output;
    auto invalid = leaf;
    invalid.kind = static_cast<event_kind>(4);
    EXPECT_EQ(result::invalid_arg, writer.write(invalid, std::nullopt, &diag));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, diag.result);
    EXPECT_EQ(OPENTLV_DIAGNOSTIC_FIELD_NONE, diag.field);
    EXPECT_FALSE(diag.has_offset);
    EXPECT_FALSE(diag.has_required);
    EXPECT_FALSE(diag.has_available);
    EXPECT_EQ(4u, writer.position());
    EXPECT_EQ(1u, writer.depth());
    EXPECT_EQ(open, output);
    EXPECT_EQ(result::invalid_length, writer.write(end));
    EXPECT_EQ(result::invalid_arg, writer.finish());
    EXPECT_EQ(result::depth, writer.write(begin, 0));
    EXPECT_EQ(open, output);
    EXPECT_EQ(4u, writer.position());
    EXPECT_EQ(8u, frame.limit);
    ASSERT_EQ(result::ok, writer.write(leaf));
    const auto filled = output;
    EXPECT_EQ(result::invalid_length, writer.write(leaf));
    EXPECT_EQ(filled, output);
    ASSERT_EQ(result::ok, writer.write(end));
    EXPECT_EQ(result::ok, writer.finish());
    EXPECT_TRUE(std::equal(output.begin(), output.end(), canonical));
}

TEST(FormatIO, FlatCursorsCopyDescriptorsAndRebaseDiagnosticsOnce)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init<capabilities>(trailer_format));
    format_reader reader;
    ASSERT_EQ(result::ok, reader.init(settings, {canonical, sizeof canonical - 1}));
    format_writer writer;
    std::array<std::uint8_t, 12> output{};
    ASSERT_EQ(result::ok, writer.init(settings, {output.data(), output.size()}));
    ASSERT_EQ(result::ok, settings.init({{1}, {1, byte_order::big_endian}}));
    decoded item{};
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(canonical + 1, item.element.tag.data);
    ASSERT_EQ(result::ok, writer.write(item.element));
    format_diagnostic diag{};
    EXPECT_EQ(result::truncated, reader.next(item, &diag));
    EXPECT_EQ(sizeof canonical - 1, diag.offset);
    EXPECT_EQ(9u, reader.position());
    EXPECT_EQ(result::buffer_too_short, writer.write(leaf.element, &diag));
    EXPECT_EQ(9u, diag.offset);
    EXPECT_EQ(4u, diag.required);
    EXPECT_EQ(3u, diag.available);
    EXPECT_TRUE(std::equal(output.begin(), output.begin() + 9, canonical));
}

TEST(FormatIO, FixedMeasuredAndUnmeasuredReservationsCanNestInEitherOrder)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init({{1}, {1, byte_order::big_endian}}));
    auto classify = [](tag_view tag, kind &role) noexcept {
        return trailer_format.classify(tag, role);
    };
    const classifier classifier(classify);
    for (bool outer_measured : {true, false}) {
        std::array<std::uint8_t, 6> output{};
        write_frame frames[2]{};
        format_tree_writer writer;
        ASSERT_EQ(result::ok,
                  writer.init(settings, {output.data(), output.size()}, frames, 2, &classifier));
        const std::optional<logical_size> unknown;
        ASSERT_EQ(result::ok, writer.write(begin, outer_measured ? 4 : unknown));
        ASSERT_EQ(result::ok, writer.write(begin, outer_measured ? unknown : 2));
        ASSERT_EQ(result::ok, writer.write(leaf));
        EXPECT_EQ(result::invalid_length, writer.write(leaf));
        ASSERT_EQ(result::ok, writer.write(end));
        ASSERT_EQ(result::ok, writer.write(end));
        const std::array<std::uint8_t, 6> expected{0x20, 4, 0x20, 2, 1, 0};
        EXPECT_EQ(expected, output);
    }
}
TEST(FormatIO, RejectsMissingCapabilitiesWithoutReplacingAnOpenStream)
{
    format settings, decode_only, uninitialized;
    ASSERT_EQ(result::ok, settings.init<capabilities>(trailer_format));
    ASSERT_EQ(result::ok, decode_only.init<format_capability::decode>(trailer_format));
    format_reader reader;
    ASSERT_EQ(result::ok, reader.init(settings, {canonical, sizeof canonical}));
    EXPECT_EQ(result::invalid_arg, reader.init(uninitialized, {}));
    format classify_only;
    ASSERT_EQ(result::ok, classify_only.init<format_capability::classify>(trailer_format));
    EXPECT_EQ(result::unsupported, reader.init(classify_only, {}));
    decoded item{};
    EXPECT_EQ(result::ok, reader.next(item));

    format_tree_reader tree;
    read_frame rf{};
    ASSERT_EQ(result::ok, tree.init(settings, {canonical, sizeof canonical}, &rf, 1));
    event e;
    ASSERT_EQ(result::ok, tree.next(e));
    EXPECT_EQ(result::unsupported, tree.init(decode_only, {}, nullptr, 0));
    EXPECT_EQ(1u, tree.depth());
    ASSERT_EQ(result::ok, tree.next(e));
    format_writer flat;
    format_tree_writer writer;
    write_frame wf{};
    std::array<std::uint8_t, 4> output{};
    ASSERT_EQ(result::ok, flat.init(settings, {output.data(), output.size()}));
    EXPECT_EQ(result::unsupported, flat.init(decode_only, {}));
    EXPECT_EQ(result::ok, flat.write(leaf.element));
    ASSERT_EQ(result::ok, writer.init(settings, {output.data(), output.size()}, &wf, 1));
    ASSERT_EQ(result::ok, writer.write(begin, 0));
    EXPECT_EQ(result::unsupported, writer.init(decode_only, {}, nullptr, 0));
    EXPECT_EQ(1u, writer.depth());
    EXPECT_EQ(result::ok, writer.write(end));
}

TEST(FormatIO, AppliesCallerAndIntrinsicKindChecksBeforePublication)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init<capabilities>(trailer_format));
    result decision = result::ok;
    kind supplied = kind::primitive;
    auto classify = [&](tag_view, kind &role) noexcept {
        role = supplied;
        return decision;
    };
    classifier extra(classify);
    format_tree_reader reader;
    read_frame read_frames[1]{};
    ASSERT_EQ(result::ok,
              reader.init(settings, {canonical, sizeof canonical}, read_frames, 1, &extra));
    event item = leaf;
    EXPECT_EQ(result::invalid_arg, reader.next(item));
    EXPECT_EQ(0u, reader.position());
    decision = result::limit;
    EXPECT_EQ(result::limit, reader.next(item));
    EXPECT_EQ(event_kind::element, item.kind);
    decision = result::ok;
    supplied = kind::constructed;
    ASSERT_EQ(result::ok, reader.next(item));
    EXPECT_EQ(result::invalid_arg, reader.next(item));
    supplied = kind::primitive;
    EXPECT_EQ(result::ok, reader.next(item));

    std::array<std::uint8_t, 8> output{};
    write_frame frame{};
    format_tree_writer writer;
    ASSERT_EQ(result::ok, writer.init(settings, {output.data(), output.size()}, &frame, 1, &extra));
    EXPECT_EQ(result::invalid_arg, writer.write(begin, 0));
    decision = result::limit;
    EXPECT_EQ(result::limit, writer.write(begin, 0));
    decision = result::ok;
    auto incorrect = leaf;
    incorrect.element.tag = begin.element.tag;
    EXPECT_EQ(result::invalid_arg, writer.write(incorrect));
    incorrect = leaf;
    incorrect.element.value = {nullptr, 1};
    EXPECT_EQ(result::null_arg, writer.write(incorrect));
    EXPECT_EQ(result::invalid_length, writer.write(begin, 256));
    EXPECT_EQ(result::invalid_arg, writer.write(end));
    EXPECT_EQ(result::invalid_arg, writer.write(leaf, 0));
    EXPECT_EQ(result::invalid_arg, writer.write({}));
    EXPECT_EQ(0u, writer.position());
    auto value = leaf;
    value.element.value = {canonical, 1};
    EXPECT_EQ(result::ok, writer.write(value));
    EXPECT_EQ(canonical[0], output[3]);
}

TEST(FormatIO, FailedEmitterDoesNotAdvanceIntoTheParentBudget)
{
    struct bad_emitter : test_format {
        enum class failure { status, prefix, trailer } mode = failure::status;
        result emit(tag_view, std::optional<kind>, const measurement &, mutable_byte_view prefix,
                    mutable_byte_view trailer, std::size_t &lead, std::size_t &tail) const noexcept
        {
            lead = prefix.size + (mode == failure::prefix ? 1u : 0u);
            tail = trailer.size + (mode == failure::trailer ? 1u : 0u);
            return mode == failure::status ? result::malformed : result::ok;
        }
    };
    std::array<std::uint8_t, 8> output{};
    write_frame frame{};
    for (auto mode : {bad_emitter::failure::status, bad_emitter::failure::prefix,
                      bad_emitter::failure::trailer}) {
        const bad_emitter faulty{{}, mode};
        format settings;
        ASSERT_EQ(result::ok, settings.init<capabilities>(faulty));
        format_tree_writer writer;
        ASSERT_EQ(result::ok, writer.init(settings, {output.data(), output.size()}, &frame, 1));
        EXPECT_EQ(result::callback, writer.write(begin, 0));
        EXPECT_EQ(0u, writer.depth());
        EXPECT_EQ(0u, writer.position());
    }
}

TEST(FormatIO, RejectsNullArgumentsAndUninitializedCursors)
{
    opentlv_format_t settings{};
    const opentlv_fixed_format_t fixed{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&settings, &fixed));
    opentlv_format_reader_t in{};
    opentlv_format_writer_t out{};
    opentlv_format_tree_reader_t reader{};
    opentlv_format_tree_writer_t writer{};
    opentlv_event_t item{};
    opentlv_format_diagnostic_t diag{};
    opentlv_classifier_t missing{};
    std::uint8_t byte{};
    opentlv_decoded_t decoded_item{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_reader_init(nullptr, nullptr, 0, &settings));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_reader_init(&in, nullptr, 1, &settings));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_reader_init(&in, nullptr, 0, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_reader_next(nullptr, &decoded_item, &diag));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_reader_next(&in, &decoded_item, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_reader_init(&in, nullptr, 0, &settings));
    EXPECT_EQ(OPENTLV_END, opentlv_format_reader_next(&in, &decoded_item, nullptr));
    in.pos = 1;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_reader_next(&in, &decoded_item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_init(nullptr, nullptr, 0, &settings));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_init(&out, nullptr, 1, &settings));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_init(&out, nullptr, 0, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_write(nullptr, nullptr, &diag));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_writer_write(&out, nullptr, nullptr));
    opentlv_element_t element{{&byte, 1}, {nullptr, 0}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_writer_write(&out, &element, &diag));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_writer_init(&out, nullptr, 0, &settings));
    EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT, opentlv_format_writer_write(&out, &element, nullptr));
    out.pos = 1;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_writer_write(&out, &element, &diag));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_reader_init(nullptr, nullptr, 0, &settings, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_reader_init(&reader, nullptr, 1, &settings, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_reader_init(&reader, nullptr, 0, &settings, nullptr, nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_reader_init(&reader, nullptr, 0, &settings, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_init(&reader, nullptr, 0, &settings,
                                                                    &missing, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_next(nullptr, &item, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_next(&reader, nullptr, &diag));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_skip(nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_reader_skip(&reader));
    reader.capacity = 1;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_reader_next(&reader, &item, &diag));
    reader.depth = 1;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_reader_skip(&reader));
    reader.capacity = 0;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_reader_next(&reader, &item, &diag));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_reader_skip(&reader));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_writer_init(nullptr, nullptr, 0, &settings, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_writer_init(&writer, nullptr, 1, &settings, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_writer_init(&writer, nullptr, 0, &settings, nullptr, nullptr, 1));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_writer_init(&writer, nullptr, 0, &settings, nullptr, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_writer_init(&writer, nullptr, 0, &settings,
                                                                    &missing, nullptr, 0));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_writer_write(nullptr, &item, nullptr, &diag));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_format_tree_writer_write(&writer, nullptr, nullptr, &diag));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_writer_finish(&writer));
    writer.output.format = settings;
    const opentlv_event_t unknown_event{};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_format_tree_writer_write(&writer, &unknown_event, nullptr, &diag));
    writer.depth = 1;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_writer_finish(&writer));
    writer.capacity = 1;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_writer_finish(&writer));
    writer.capacity = 0;
    writer.depth = 0;
    writer.output.capacity = 1;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_format_tree_writer_finish(&writer));
    writer.output.capacity = 0;
    writer.output.pos = 1;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_writer_finish(&writer));
}

TEST(FormatIO, MeasuredFixedEmissionUsesTheConfiguredLengthOrder)
{
    for (auto order : {byte_order::big_endian, byte_order::little_endian}) {
        format settings;
        ASSERT_EQ(result::ok, settings.init({{1}, {2, order}}));
        auto classify = [](tag_view tag, kind &role) noexcept {
            return trailer_format.classify(tag, role);
        };
        classifier kinds(classify);
        format_tree_writer writer;
        write_frame frame{};
        std::array<std::uint8_t, 6> bytes{};
        ASSERT_EQ(result::ok,
                  writer.init(settings, {bytes.data(), bytes.size()}, &frame, 1, &kinds));
        ASSERT_EQ(result::ok, writer.write(begin, 3));
        ASSERT_EQ(result::ok, writer.write(leaf));
        ASSERT_EQ(result::ok, writer.write(end));
        EXPECT_EQ(3u, bytes[order == byte_order::big_endian ? 2 : 1]);
    }
}

TEST(FormatIO, ChecksOutputCapacityAndOpenFrameBoundsBeforePublication)
{
    const opentlv_fixed_format_t fixed{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_format_t descriptor{};
    opentlv_format_writer_t flat{};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_writer_init(&flat, nullptr, 0, &descriptor));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&descriptor, &fixed));
    auto classify = [](tag_view tag, kind &role) noexcept {
        return trailer_format.classify(tag, role);
    };
    const auto kinds = to_c(classifier(classify));
    opentlv_format_tree_writer_t writer{};
    write_frame frame{};
    std::array<std::uint8_t, 258> output{};
    const auto open = to_c(begin);
    const auto close = to_c(end);
    const auto child = to_c(leaf);
    ASSERT_EQ(OPENTLV_OK,
              opentlv_format_tree_writer_init(&writer, nullptr, 0, &descriptor, &kinds, &frame, 1));
    EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT,
              opentlv_format_tree_writer_write(&writer, &child, nullptr, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_writer_init(&writer, output.data(), output.size(),
                                                          &descriptor, &kinds, &frame, 1));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_writer_write(&writer, &open, nullptr, nullptr));
    // A caller-damaged position is still inside the allocation but exceeds the wire limit.
    writer.output.pos = output.size();
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_format_tree_writer_write(&writer, &child, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_format_tree_writer_write(&writer, &close, nullptr, nullptr));
    EXPECT_EQ(1u, writer.depth);
    EXPECT_EQ(0u, output[1]);

    opentlv_format_tree_reader_t reader{};
    read_frame rf{};
    opentlv_event_t item{};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_init(&reader, output.data(), 2, &descriptor,
                                                          &kinds, &rf, 1));
    ASSERT_EQ(OPENTLV_OK, opentlv_format_tree_reader_next(&reader, &item, nullptr));
    rf.value_end = 3;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_format_tree_reader_next(&reader, &item, nullptr));
}

#if SIZE_MAX < UINT64_MAX
TEST(FormatIO, MeasuredBeginChecksTheNativeExtentBeforeWritingItsPrefix)
{
    format settings;
    ASSERT_EQ(result::ok, settings.init({{1}, {8, byte_order::big_endian}}));
    auto classify = [](tag_view tag, kind &role) noexcept {
        return trailer_format.classify(tag, role);
    };
    classifier kinds(classify);
    format_tree_writer writer;
    write_frame frame{};
    std::uint8_t byte = 0xcc;
    ASSERT_EQ(result::ok, writer.init(settings, {&byte, 1}, &frame, 1, &kinds));
    EXPECT_EQ(result::native_size, writer.write(begin, SIZE_MAX));
    EXPECT_EQ(0u, writer.position());
    EXPECT_EQ(0xcc, byte);
}
#endif

} // namespace
