#include <opentlv/io/reader/tree_reader.hpp>

#include "expect_view.h"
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
using opentlv_test::ExpectView;

constexpr core::fixed_format one_byte{{1}, {1, core::byte_order::big_endian}};
constexpr std::uint8_t marker[] = {0x5a, 0xa5};
constexpr core::event stale_event{core::event_kind::element, 71, 72, {{marker, 1}, {marker, 2}}};
constexpr core::diagnostic stale{core::result::invalid_arg, core::field::element, 77, 89, 63};

static_assert(std::is_nothrow_default_constructible_v<io::tree_reader>);
static_assert(!std::is_copy_constructible_v<io::tree_reader>);
static_assert(!std::is_copy_assignable_v<io::tree_reader>);
static_assert(!std::is_move_constructible_v<io::tree_reader>);
static_assert(!std::is_move_assignable_v<io::tree_reader>);
static_assert(noexcept(std::declval<io::tree_reader &>().init({}, {}, {}, {})));
static_assert(noexcept(std::declval<io::tree_reader &>().next(std::declval<core::event &>())));
static_assert(noexcept(std::declval<io::tree_reader &>().skip()));
static_assert(noexcept(std::declval<const io::tree_reader &>().position()));
static_assert(noexcept(std::declval<const io::tree_reader &>().depth()));
static_assert(noexcept(std::declval<const io::tree_reader &>().format()));

// Tags 20 and 21 are constructed, as in the structural contract. Tag 7F is rejected.
struct containers {
    core::result operator()(core::tag_view tag, core::kind &role) const noexcept
    {
        if (tag.data[0] == 0x7f) {
            return core::result::invalid_tag_size;
        }
        const bool constructed = tag.data[0] == 0x20 || tag.data[0] == 0x21;
        role = constructed ? core::kind::constructed : core::kind::primitive;
        return core::result::ok;
    }
};
const containers policy;

void ExpectEvent(const tlv_event_t &expected, const core::event &actual)
{
    EXPECT_EQ(core::from_c(expected.kind), actual.kind);
    EXPECT_EQ(expected.depth, actual.depth);
    EXPECT_EQ(expected.offset, actual.offset);
    ExpectView(expected.element, core::to_c(actual.element));
}

void ExpectDiagnostic(const tlv_diagnostic_t &expected, const core::diagnostic &actual)
{
    EXPECT_EQ(core::from_c(expected.result), actual.result);
    EXPECT_EQ(core::from_c(expected.field), actual.field);
    EXPECT_EQ(expected.offset, actual.offset);
    EXPECT_EQ(expected.required, actual.required);
    EXPECT_EQ(expected.available, actual.available);
}

TEST(CppTreeReader, MatchesCEventsResultsAndDiagnostics)
{
    const bytes inputs[] = {
        {},
        {0x20, 0x05, 0x01, 0x01, 0xaa, 0x21, 0x00, 0x02, 0x00}, // nested, then another root
        {0x20, 0x04, 0x21, 0x02, 0x01, 0x00},                   // two open elements
        {0x20, 0x03, 0x01, 0x05, 0xaa},                         // child beyond its parent
        {0x01, 0x00, 0x20, 0x05, 0x01},                         // truncated root
        {0x20, 0x02, 0x7f, 0x00},                               // rejected tag
    };
    const auto c_format = core::to_c(one_byte);
    const auto c_policy = core::to_c(core::classifier{policy});
    for (const auto &input : inputs) {
        for (std::size_t capacity = 0; capacity <= 2; ++capacity) {
            SCOPED_TRACE(testing::Message() << input.size() << " bytes, capacity " << capacity);
            std::array<tlv_frame_t, 2> c_frames{}, frames{}, plain_frames{};
            tlv_tree_reader_t c_reader{};
            io::tree_reader reader, plain;
            ASSERT_EQ(TLV_OK, tlv_tree_reader_init(&c_reader, input.data(), input.size(), &c_format,
                                                   &c_policy, c_frames.data(), capacity));
            ASSERT_EQ(core::result::ok,
                      reader.init(one_byte, {input.data(), input.size()}, core::classifier{policy},
                                  {frames.data(), capacity}));
            ASSERT_EQ(core::result::ok,
                      plain.init(one_byte, {input.data(), input.size()}, core::from_c(c_policy),
                                 {plain_frames.data(), capacity}));
            tlv_event_t c_event = core::to_c(stale_event);
            auto event = stale_event, plain_event = stale_event;
            tlv_result_t c_result;
            do {
                tlv_diagnostic_t c_details{};
                auto details = stale;
                c_result = tlv_tree_reader_next_with_diagnostic(&c_reader, &c_event, &c_details);
                ASSERT_EQ(core::from_c(c_result), reader.next(event, &details));
                ASSERT_EQ(core::from_c(c_result), plain.next(plain_event));
                ExpectEvent(c_event, event);
                ExpectEvent(c_event, plain_event);
                ExpectDiagnostic(c_details, details);
                EXPECT_EQ(c_reader.pos, reader.position());
                EXPECT_EQ(c_reader.depth, reader.depth());
                EXPECT_EQ(c_reader.pos, plain.position());
            } while (c_result == TLV_OK);
            EXPECT_EQ(core::from_c(c_result), reader.next(event));
            ExpectEvent(c_event, event);
        }
    }
}

TEST(CppTreeReader, SkipsTheRemainingChildrenLikeC)
{
    const bytes input{0x20, 0x06, 0x01, 0x00, 0x21, 0x02, 0x02, 0x00, 0x03, 0x00};
    const auto c_format = core::to_c(one_byte);
    const auto c_policy = core::to_c(core::classifier{policy});
    std::array<tlv_frame_t, 1> c_frames{}, frames{};
    tlv_tree_reader_t c_reader{};
    io::tree_reader reader;
    ASSERT_EQ(TLV_OK, tlv_tree_reader_init(&c_reader, input.data(), input.size(), &c_format,
                                           &c_policy, c_frames.data(), c_frames.size()));
    ASSERT_EQ(core::result::ok,
              reader.init(one_byte, {input.data(), input.size()}, core::classifier{policy},
                          {frames.data(), frames.size()}));
    EXPECT_EQ(core::from_c(tlv_tree_reader_skip(&c_reader)), reader.skip());
    tlv_event_t c_event{};
    core::event event{};
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(TLV_OK, tlv_tree_reader_next(&c_reader, &c_event));
        ASSERT_EQ(core::result::ok, reader.next(event));
        ExpectEvent(c_event, event);
    }
    // The deeper element 21 would exceed the single frame, but skipping avoids reading it.
    ASSERT_EQ(core::result::ok, reader.skip());
    // The element stays open until its END, so a repeated skip changes nothing.
    ASSERT_EQ(core::result::ok, reader.skip());
    ASSERT_EQ(TLV_OK, tlv_tree_reader_skip(&c_reader));
    EXPECT_EQ(c_reader.pos, reader.position());
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(TLV_OK, tlv_tree_reader_next(&c_reader, &c_event));
        ASSERT_EQ(core::result::ok, reader.next(event));
        ExpectEvent(c_event, event);
    }
    EXPECT_EQ(core::event_kind::element, event.kind);
    EXPECT_EQ(core::result::end, reader.next(event));
    EXPECT_EQ(0u, reader.depth());
}

TEST(CppTreeReader, RejectsUseBeforeInitializationAndPreservesStateOnFailure)
{
    io::tree_reader reader;
    auto event = stale_event;
    auto details = stale;
    EXPECT_EQ(core::result::invalid_arg, reader.next(event, &details));
    ExpectDiagnostic({TLV_ERR_INVALID_ARG, TLV_FIELD_NONE, 0, 0, 0}, details);
    EXPECT_EQ(core::result::invalid_arg, reader.next(event));
    EXPECT_EQ(core::result::invalid_arg, reader.skip());
    ExpectEvent(core::to_c(stale_event), event);
    EXPECT_EQ(core::result::null_arg, reader.init(one_byte, {}, {}, {}));
    EXPECT_EQ(core::result::invalid_arg, reader.next(event));

    const bytes input{0x20, 0x00};
    std::array<core::frame, 1> frames{{{11, 12}}};
    ASSERT_EQ(core::result::ok,
              reader.init(one_byte, {input.data(), input.size()}, core::classifier{policy},
                          {frames.data(), frames.size()}));
    ASSERT_EQ(core::result::ok, reader.next(event));
    EXPECT_EQ(core::event_kind::begin, event.kind);
    EXPECT_EQ(1u, reader.depth());
    const core::fixed_format oversized{{SIZE_MAX}, one_byte.length};
    EXPECT_EQ(core::result::null_arg,
              reader.init(one_byte, {nullptr, 1}, core::classifier{policy}, {}));
    EXPECT_EQ(core::result::null_arg,
              reader.init(one_byte, {}, core::classifier{policy}, {nullptr, 1}));
    EXPECT_EQ(core::result::invalid_arg, reader.init({}, {}, core::classifier{policy}, {}));
    EXPECT_EQ(core::result::overflow, reader.init(oversized, {}, core::classifier{policy}, {}));
    EXPECT_EQ(2u, reader.position());
    EXPECT_EQ(1u, reader.depth());
    EXPECT_EQ(1u, reader.format().identifier.size);
    ASSERT_EQ(core::result::ok, reader.next(event));
    EXPECT_EQ(core::event_kind::end, event.kind);
    EXPECT_EQ(core::result::end, reader.next(event, &details));
    ExpectDiagnostic({TLV_END, TLV_FIELD_NONE, 0, 0, 0}, details);
    EXPECT_EQ(core::event_kind::end, event.kind);
}

} // namespace
