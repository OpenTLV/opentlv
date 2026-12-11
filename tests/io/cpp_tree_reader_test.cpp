#include <opentlv/io/reader/tree_reader.hpp>

#include "expect_view.h"
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using bytes = std::vector<std::uint8_t>;
using opentlv_test::ExpectView;

constexpr opentlv::fixed_format one_byte{{1}, {1, opentlv::byte_order::big_endian}};
constexpr std::uint8_t marker[] = {0x5a, 0xa5};
constexpr opentlv::event stale_event{
    opentlv::event_kind::element, 71, 72, {{marker, 1}, {marker, 2}}};
constexpr opentlv::diagnostic stale{opentlv::result::invalid_arg,
                                    opentlv::diagnostic_field::element, 77, 89, 63};

static_assert(std::is_nothrow_default_constructible_v<opentlv::tree_reader>);
static_assert(!std::is_copy_constructible_v<opentlv::tree_reader>);
static_assert(!std::is_copy_assignable_v<opentlv::tree_reader>);
static_assert(!std::is_move_constructible_v<opentlv::tree_reader>);
static_assert(!std::is_move_assignable_v<opentlv::tree_reader>);
static_assert(noexcept(std::declval<opentlv::tree_reader &>().init({}, {}, {}, {})));
static_assert(
    noexcept(std::declval<opentlv::tree_reader &>().next(std::declval<opentlv::event &>())));
static_assert(noexcept(std::declval<opentlv::tree_reader &>().skip()));
static_assert(noexcept(std::declval<const opentlv::tree_reader &>().position()));
static_assert(noexcept(std::declval<const opentlv::tree_reader &>().depth()));
static_assert(noexcept(std::declval<const opentlv::tree_reader &>().format()));

// Tags 20 and 21 are constructed, as in the structural contract. Tag 7F is rejected.
struct containers {
    opentlv::result operator()(opentlv::tag_view tag, opentlv::kind &role) const noexcept
    {
        if (tag.data[0] == 0x7f) {
            return opentlv::result::invalid_tag_size;
        }
        const bool constructed = tag.data[0] == 0x20 || tag.data[0] == 0x21;
        role = constructed ? opentlv::kind::constructed : opentlv::kind::primitive;
        return opentlv::result::ok;
    }
};
const containers policy;

void ExpectEvent(const opentlv_event_t &expected, const opentlv::event &actual)
{
    EXPECT_EQ(opentlv::from_c(expected.kind), actual.kind);
    EXPECT_EQ(expected.depth, actual.depth);
    EXPECT_EQ(expected.offset, actual.offset);
    ExpectView(expected.element, opentlv::to_c(actual.element));
}

void ExpectDiagnostic(const opentlv_diagnostic_t &expected, const opentlv::diagnostic &actual)
{
    EXPECT_EQ(opentlv::from_c(expected.result), actual.result);
    EXPECT_EQ(opentlv::from_c(expected.field), actual.field);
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
    const auto c_format = opentlv::to_c(one_byte);
    const auto c_policy = opentlv::to_c(opentlv::classifier{policy});
    for (const auto &input : inputs) {
        for (std::size_t capacity = 0; capacity <= 2; ++capacity) {
            SCOPED_TRACE(testing::Message() << input.size() << " bytes, capacity " << capacity);
            std::array<opentlv_frame_t, 2> c_frames{}, frames{}, plain_frames{};
            opentlv_tree_reader_t c_reader{};
            opentlv::tree_reader reader, plain;
            ASSERT_EQ(OPENTLV_OK,
                      opentlv_tree_reader_init(&c_reader, input.data(), input.size(), &c_format,
                                               &c_policy, c_frames.data(), capacity));
            ASSERT_EQ(opentlv::result::ok,
                      reader.init(one_byte, {input.data(), input.size()},
                                  opentlv::classifier{policy}, {frames.data(), capacity}));
            ASSERT_EQ(opentlv::result::ok,
                      plain.init(one_byte, {input.data(), input.size()}, opentlv::from_c(c_policy),
                                 {plain_frames.data(), capacity}));
            opentlv_event_t c_event = opentlv::to_c(stale_event);
            auto event = stale_event, plain_event = stale_event;
            opentlv_result_t c_result;
            do {
                opentlv_diagnostic_t c_details{};
                auto details = stale;
                c_result =
                    opentlv_tree_reader_next_with_diagnostic(&c_reader, &c_event, &c_details);
                ASSERT_EQ(opentlv::from_c(c_result), reader.next(event, &details));
                ASSERT_EQ(opentlv::from_c(c_result), plain.next(plain_event));
                ExpectEvent(c_event, event);
                ExpectEvent(c_event, plain_event);
                ExpectDiagnostic(c_details, details);
                EXPECT_EQ(c_reader.pos, reader.position());
                EXPECT_EQ(c_reader.depth, reader.depth());
                EXPECT_EQ(c_reader.pos, plain.position());
            } while (c_result == OPENTLV_OK);
            EXPECT_EQ(opentlv::from_c(c_result), reader.next(event));
            ExpectEvent(c_event, event);
        }
    }
}

TEST(CppTreeReader, ReportsClassifierTruncationWithoutFieldCounts)
{
    const bytes input{0x01, 0x00};
    const auto reject = [](opentlv::tag_view, opentlv::kind &) noexcept {
        return opentlv::result::truncated;
    };
    opentlv::tree_reader reader;
    ASSERT_EQ(opentlv::result::ok,
              reader.init(one_byte, {input.data(), input.size()}, opentlv::classifier{reject}, {}));

    auto event = stale_event;
    auto details = stale;
    EXPECT_EQ(opentlv::result::truncated, reader.next(event, &details));
    ExpectDiagnostic({OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, details);
    ExpectEvent(opentlv::to_c(stale_event), event);
    EXPECT_EQ(0u, reader.position());
}

TEST(CppTreeReader, SkipsTheRemainingChildrenLikeC)
{
    const bytes input{0x20, 0x06, 0x01, 0x00, 0x21, 0x02, 0x02, 0x00, 0x03, 0x00};
    const auto c_format = opentlv::to_c(one_byte);
    const auto c_policy = opentlv::to_c(opentlv::classifier{policy});
    std::array<opentlv_frame_t, 1> c_frames{}, frames{};
    opentlv_tree_reader_t c_reader{};
    opentlv::tree_reader reader;
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&c_reader, input.data(), input.size(), &c_format,
                                                   &c_policy, c_frames.data(), c_frames.size()));
    ASSERT_EQ(opentlv::result::ok,
              reader.init(one_byte, {input.data(), input.size()}, opentlv::classifier{policy},
                          {frames.data(), frames.size()}));
    EXPECT_EQ(opentlv::from_c(opentlv_tree_reader_skip(&c_reader)), reader.skip());
    opentlv_event_t c_event{};
    opentlv::event event{};
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c_reader, &c_event));
        ASSERT_EQ(opentlv::result::ok, reader.next(event));
        ExpectEvent(c_event, event);
    }
    // The deeper element 21 would exceed the single frame, but skipping avoids reading it.
    ASSERT_EQ(opentlv::result::ok, reader.skip());
    // The element stays open until its END, so a repeated skip changes nothing.
    ASSERT_EQ(opentlv::result::ok, reader.skip());
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_skip(&c_reader));
    EXPECT_EQ(c_reader.pos, reader.position());
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&c_reader, &c_event));
        ASSERT_EQ(opentlv::result::ok, reader.next(event));
        ExpectEvent(c_event, event);
    }
    EXPECT_EQ(opentlv::event_kind::element, event.kind);
    EXPECT_EQ(opentlv::result::end, reader.next(event));
    EXPECT_EQ(0u, reader.depth());
}

TEST(CppTreeReader, RejectsUseBeforeInitializationAndPreservesStateOnFailure)
{
    opentlv::tree_reader reader;
    auto event = stale_event;
    auto details = stale;
    EXPECT_EQ(opentlv::result::invalid_arg, reader.next(event, &details));
    ExpectDiagnostic({OPENTLV_ERR_INVALID_ARG, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, details);
    EXPECT_EQ(opentlv::result::invalid_arg, reader.next(event));
    EXPECT_EQ(opentlv::result::invalid_arg, reader.skip());
    ExpectEvent(opentlv::to_c(stale_event), event);
    EXPECT_EQ(opentlv::result::null_arg, reader.init(one_byte, {}, {}, {}));
    EXPECT_EQ(opentlv::result::invalid_arg, reader.next(event));

    const bytes input{0x20, 0x00};
    std::array<opentlv::frame, 1> frames{{{11, 12}}};
    ASSERT_EQ(opentlv::result::ok,
              reader.init(one_byte, {input.data(), input.size()}, opentlv::classifier{policy},
                          {frames.data(), frames.size()}));
    ASSERT_EQ(opentlv::result::ok, reader.next(event));
    EXPECT_EQ(opentlv::event_kind::begin, event.kind);
    EXPECT_EQ(1u, reader.depth());
    const opentlv::fixed_format oversized{{SIZE_MAX}, one_byte.length};
    EXPECT_EQ(opentlv::result::null_arg,
              reader.init(one_byte, {nullptr, 1}, opentlv::classifier{policy}, {}));
    EXPECT_EQ(opentlv::result::null_arg,
              reader.init(one_byte, {}, opentlv::classifier{policy}, {nullptr, 1}));
    EXPECT_EQ(opentlv::result::invalid_arg, reader.init({}, {}, opentlv::classifier{policy}, {}));
    EXPECT_EQ(opentlv::result::overflow,
              reader.init(oversized, {}, opentlv::classifier{policy}, {}));
    EXPECT_EQ(2u, reader.position());
    EXPECT_EQ(1u, reader.depth());
    EXPECT_EQ(1u, reader.format().identifier.size);
    ASSERT_EQ(opentlv::result::ok, reader.next(event));
    EXPECT_EQ(opentlv::event_kind::end, event.kind);
    EXPECT_EQ(opentlv::result::end, reader.next(event, &details));
    ExpectDiagnostic({OPENTLV_END, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0}, details);
    EXPECT_EQ(opentlv::event_kind::end, event.kind);
}

} // namespace
