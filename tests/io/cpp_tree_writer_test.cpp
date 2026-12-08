#include <opentlv/io/reader/tree_reader.hpp>
#include <opentlv/io/writer/tree_writer.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
namespace core = opentlv::core;
namespace io = opentlv::io;
using bytes = std::vector<std::uint8_t>;

constexpr core::fixed_format one_byte{{1}, {1, core::byte_order::big_endian}};
constexpr core::diagnostic stale{core::result::invalid_arg, core::field::tag, 77, 89, 63};

static_assert(std::is_nothrow_default_constructible_v<io::tree_writer>);
static_assert(!std::is_copy_constructible_v<io::tree_writer>);
static_assert(!std::is_copy_assignable_v<io::tree_writer>);
static_assert(!std::is_move_constructible_v<io::tree_writer>);
static_assert(!std::is_move_assignable_v<io::tree_writer>);
static_assert(noexcept(std::declval<io::tree_writer &>().init({}, {}, {}, {})));
static_assert(noexcept(std::declval<io::tree_writer &>().write({})));
static_assert(noexcept(std::declval<const io::tree_writer &>().finish()));
static_assert(noexcept(std::declval<const io::tree_writer &>().position()));
static_assert(noexcept(std::declval<const io::tree_writer &>().depth()));
static_assert(noexcept(std::declval<const io::tree_writer &>().format()));

// Tags 20 and 21 are constructed, as in the structural contract.
core::result containers(core::tag_view tag, core::kind &role) noexcept
{
    const bool constructed = tag.data[0] == 0x20 || tag.data[0] == 0x21;
    role = constructed ? core::kind::constructed : core::kind::primitive;
    return core::result::ok;
}
const auto policy = &containers;

constexpr std::uint8_t outer = 0x20, inner = 0x21, leaf = 0x01, payload[] = {0xaa, 0xbb};
const core::event begin_outer{core::event_kind::begin, 0, 0, {{&outer, 1}, {}}};
const core::event begin_inner{core::event_kind::begin, 0, 0, {{&inner, 1}, {}}};
const core::event element{core::event_kind::element, 0, 0, {{&leaf, 1}, {payload, 2}}};
const core::event empty{core::event_kind::element, 0, 0, {{&leaf, 1}, {}}};
const core::event end{core::event_kind::end, 0, 0, {}};

void ExpectDiagnostic(const tlv_diagnostic_t &expected, const core::diagnostic &actual)
{
    EXPECT_EQ(core::from_c(expected.result), actual.result);
    EXPECT_EQ(core::from_c(expected.field), actual.field);
    EXPECT_EQ(expected.offset, actual.offset);
    EXPECT_EQ(expected.required, actual.required);
    EXPECT_EQ(expected.available, actual.available);
}

// Write the events with C and both C++ call forms into buffers of the given
// capacity and compare each result, diagnostic, cursor and byte.
void ExpectSameAsC(const std::vector<core::event> &events, std::size_t capacity,
                   std::size_t frame_capacity)
{
    SCOPED_TRACE(testing::Message() << "capacity " << capacity << ", frames " << frame_capacity);
    const auto c_format = core::to_c(one_byte);
    const auto c_policy = core::to_c(core::classifier{policy});
    bytes c_output(capacity + 1, 0xcd), output = c_output, plain_output = c_output;
    std::array<tlv_frame_t, 2> c_frames{}, frames{}, plain_frames{};
    tlv_tree_writer_t c_writer{};
    io::tree_writer writer, plain;
    ASSERT_EQ(TLV_OK, tlv_tree_writer_init(&c_writer, c_output.data(), capacity, &c_format,
                                           &c_policy, c_frames.data(), frame_capacity));
    ASSERT_EQ(core::result::ok,
              writer.init(one_byte, {output.data(), capacity}, core::classifier{policy},
                          {frames.data(), frame_capacity}));
    ASSERT_EQ(core::result::ok,
              plain.init(one_byte, {plain_output.data(), capacity}, core::from_c(c_policy),
                         {plain_frames.data(), frame_capacity}));
    for (const auto &event : events) {
        const auto c_event = core::to_c(event);
        tlv_diagnostic_t c_details{};
        auto details = stale;
        const auto c_result =
            tlv_tree_writer_write_with_diagnostic(&c_writer, &c_event, &c_details);
        EXPECT_EQ(core::from_c(c_result), writer.write(event, &details));
        EXPECT_EQ(core::from_c(c_result), plain.write(event));
        ExpectDiagnostic(c_details, details);
        EXPECT_EQ(c_writer.pos, writer.position());
        EXPECT_EQ(c_writer.depth, writer.depth());
        EXPECT_EQ(c_writer.pos, plain.position());
        EXPECT_EQ(core::from_c(tlv_tree_writer_finish(&c_writer)), writer.finish());
    }
    EXPECT_EQ(c_output, output);
    EXPECT_EQ(c_output, plain_output);
}

TEST(CppTreeWriter, MatchesCForValidAndInvalidSequencesAtEveryCapacity)
{
    const std::vector<std::vector<core::event>> sequences{
        {begin_outer, element, begin_inner, end, end, empty},
        {begin_outer, begin_inner, empty, end, element, end},
        {end},
        {begin_outer, end, end},
        {{core::event_kind::element, 0, 0, {{&outer, 1}, {}}}},
        {{core::event_kind::begin, 0, 0, {{&leaf, 1}, {}}}},
        {{}, element},
    };
    for (const auto &events : sequences) {
        for (std::size_t frames = 0; frames <= 2; ++frames) {
            for (std::size_t capacity = 0; capacity <= 12; ++capacity) {
                ExpectSameAsC(events, capacity, frames);
            }
        }
    }
}

TEST(CppTreeWriter, ReproducesTheInputFromTreeReaderEvents)
{
    const bytes input{0x20, 0x08, 0x01, 0x00, 0x21, 0x02, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0xee};
    std::array<core::frame, 2> read_frames{}, write_frames{};
    io::tree_reader reader;
    io::tree_writer writer;
    bytes output(input.size(), 0xcd);
    ASSERT_EQ(core::result::ok,
              reader.init(one_byte, {input.data(), input.size()}, core::classifier{policy},
                          {read_frames.data(), read_frames.size()}));
    ASSERT_EQ(core::result::ok,
              writer.init(reader.format(), {output.data(), output.size()}, core::classifier{policy},
                          {write_frames.data(), write_frames.size()}));
    core::event event{};
    core::result result;
    while ((result = reader.next(event)) == core::result::ok) {
        ASSERT_EQ(core::result::ok, writer.write(event));
        EXPECT_EQ(reader.depth(), writer.depth());
    }
    EXPECT_EQ(core::result::end, result);
    EXPECT_EQ(core::result::ok, writer.finish());
    EXPECT_EQ(input.size(), writer.position());
    EXPECT_EQ(input, output);
}

TEST(CppTreeWriter, RejectsUseBeforeInitializationAndPreservesStateOnFailure)
{
    io::tree_writer writer;
    auto details = stale;
    EXPECT_EQ(core::result::invalid_arg, writer.write(empty, &details));
    ExpectDiagnostic({TLV_ERR_INVALID_ARG, TLV_FIELD_NONE, 0, 0, 0}, details);
    EXPECT_EQ(core::result::invalid_arg, writer.write(end));
    EXPECT_EQ(core::result::invalid_arg, writer.finish());
    bytes output(4, 0xcd);
    EXPECT_EQ(core::result::null_arg,
              writer.init(one_byte, {output.data(), output.size()}, {}, {}));
    EXPECT_EQ(core::result::invalid_arg, writer.finish());

    std::array<core::frame, 1> frames{{{11, 12}}};
    ASSERT_EQ(core::result::ok,
              writer.init(one_byte, {output.data(), output.size()}, core::classifier{policy},
                          {frames.data(), frames.size()}));
    EXPECT_EQ(core::result::ok, writer.finish());
    ASSERT_EQ(core::result::ok, writer.write(begin_outer));
    EXPECT_EQ(core::result::invalid_arg, writer.finish());
    const core::fixed_format two_byte{{2}, one_byte.length};
    EXPECT_EQ(core::result::null_arg,
              writer.init(two_byte, {nullptr, 1}, core::classifier{policy}, {}));
    EXPECT_EQ(core::result::invalid_arg, writer.init({}, {}, core::classifier{policy}, {}));
    EXPECT_EQ(2u, writer.position());
    EXPECT_EQ(1u, writer.depth());
    EXPECT_EQ(1u, writer.format().identifier.size);
    EXPECT_EQ(core::result::buffer_too_short, writer.write(element, &details));
    ExpectDiagnostic({TLV_ERR_BUFFER_TOO_SHORT, TLV_FIELD_ELEMENT, 2, 4, 2}, details);
    ASSERT_EQ(core::result::ok, writer.write(empty));
    ASSERT_EQ(core::result::ok, writer.write(end));
    EXPECT_EQ(core::result::ok, writer.finish());
    EXPECT_EQ((bytes{0x20, 0x02, 0x01, 0x00}), output);
}

} // namespace
