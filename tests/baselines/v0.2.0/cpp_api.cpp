#include <opentlv/tlv.hpp>

#include <cstddef>
#include <type_traits>

// C++17 additions accepted for v0.2.0. The v0.1.0 probe in the same
// executable keeps checking every released overload and member signature.
namespace {
using namespace opentlv;
using opentlv::tree_reader;
using opentlv::tree_writer;

template<typename Signature> constexpr bool accepts(Signature)
{
    return true;
}

static_assert(accepts<opentlv_kind_t (*)(kind) noexcept>(to_c) &&
              accepts<kind (*)(opentlv_kind_t) noexcept>(from_c));
static_assert(accepts<opentlv_event_kind_t (*)(event_kind) noexcept>(to_c) &&
              accepts<event_kind (*)(opentlv_event_kind_t) noexcept>(from_c));
static_assert(accepts<opentlv_event_t (*)(const event &) noexcept>(to_c) &&
              accepts<event (*)(const opentlv_event_t &) noexcept>(from_c));
static_assert(accepts<opentlv_classifier_t (*)(const classifier &) noexcept>(to_c) &&
              accepts<classifier (*)(const opentlv_classifier_t &) noexcept>(from_c));
static_assert(accepts<result (*)(const classifier &, tag_view, kind &) noexcept>(classify));

static_assert(static_cast<int>(kind::primitive) == 0 && static_cast<int>(kind::constructed) == 1);
static_assert(static_cast<int>(event_kind::begin) == 1 &&
              static_cast<int>(event_kind::element) == 2 && static_cast<int>(event_kind::end) == 3);
static_assert(std::is_same_v<decltype(event::kind), event_kind> &&
              std::is_same_v<decltype(event::depth), std::size_t> &&
              std::is_same_v<decltype(event::offset), std::size_t> &&
              std::is_same_v<decltype(event::element), element_view>);
static_assert(std::is_same_v<frame, opentlv_frame_t>);
static_assert(std::is_same_v<decltype(frame_workspace::data), frame *> &&
              std::is_same_v<decltype(frame_workspace::size), std::size_t>);

static_assert(accepts<result (tree_reader::*)(const fixed_format &, byte_view, const classifier &,
                                              frame_workspace) noexcept>(&tree_reader::init));
static_assert(accepts<result (tree_reader::*)(event &, diagnostic *) noexcept>(&tree_reader::next));
static_assert(accepts<result (tree_reader::*)() noexcept>(&tree_reader::skip));
static_assert(accepts<std::size_t (tree_reader::*)() const noexcept>(&tree_reader::position));
static_assert(accepts<std::size_t (tree_reader::*)() const noexcept>(&tree_reader::depth));
static_assert(accepts<fixed_format (tree_reader::*)() const noexcept>(&tree_reader::format));

static_assert(
    accepts<result (tree_writer::*)(const fixed_format &, mutable_byte_view, const classifier &,
                                    frame_workspace) noexcept>(&tree_writer::init));
static_assert(
    accepts<result (tree_writer::*)(const event &, diagnostic *) noexcept>(&tree_writer::write));
static_assert(accepts<result (tree_writer::*)() const noexcept>(&tree_writer::finish));
static_assert(accepts<std::size_t (tree_writer::*)() const noexcept>(&tree_writer::position));
static_assert(accepts<std::size_t (tree_writer::*)() const noexcept>(&tree_writer::depth));
static_assert(accepts<fixed_format (tree_writer::*)() const noexcept>(&tree_writer::format));
} // namespace
