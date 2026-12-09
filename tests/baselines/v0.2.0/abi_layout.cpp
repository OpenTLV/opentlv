#include <opentlv/document/document.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>
#include <opentlv/tlv.h>

#include <cstddef>
#include <type_traits>

// Additions accepted for v0.2.0. The v0.1.0 probe in the same executable
// keeps checking every released declaration, value and layout.
#define OPENTLV_ABI_FUNCTION(Return, Name, Args)                                                   \
    static_assert(std::is_same_v<decltype(&Name), Return(*) Args>, #Name);
#include "core.h"
#include "io.h"
#include "document.h"
#undef OPENTLV_ABI_FUNCTION

static_assert(
    std::is_same_v<tlv_classify_fn_t, tlv_result_t (*)(void *, const tlv_tag_t *, tlv_kind_t *)>);
static_assert(std::is_same_v<tlv_allocate_fn_t, void *(*)(void *, size_t)>);
static_assert(std::is_same_v<tlv_release_fn_t, void (*)(void *, void *, size_t)>);
#define CHECK_MEMBER(Record, Member, Type)                                                         \
    static_assert(std::is_same_v<decltype(Record::Member), Type>)
CHECK_MEMBER(tlv_classifier_t, classify, tlv_classify_fn_t);
CHECK_MEMBER(tlv_classifier_t, context, void *);
CHECK_MEMBER(tlv_event_t, kind, tlv_event_kind_t);
CHECK_MEMBER(tlv_event_t, depth, size_t);
CHECK_MEMBER(tlv_event_t, offset, size_t);
CHECK_MEMBER(tlv_event_t, element, tlv_element_t);
CHECK_MEMBER(tlv_frame_t, start, size_t);
CHECK_MEMBER(tlv_frame_t, end, size_t);
CHECK_MEMBER(tlv_tree_reader_t, data, const uint8_t *);
CHECK_MEMBER(tlv_tree_reader_t, size, size_t);
CHECK_MEMBER(tlv_tree_reader_t, pos, size_t);
CHECK_MEMBER(tlv_tree_reader_t, format, tlv_fixed_format_t);
CHECK_MEMBER(tlv_tree_reader_t, classifier, tlv_classifier_t);
CHECK_MEMBER(tlv_tree_reader_t, frames, tlv_frame_t *);
CHECK_MEMBER(tlv_tree_reader_t, capacity, size_t);
CHECK_MEMBER(tlv_tree_reader_t, depth, size_t);
CHECK_MEMBER(tlv_tree_writer_t, data, uint8_t *);
CHECK_MEMBER(tlv_tree_writer_t, capacity, size_t);
CHECK_MEMBER(tlv_tree_writer_t, pos, size_t);
CHECK_MEMBER(tlv_tree_writer_t, format, tlv_fixed_format_t);
CHECK_MEMBER(tlv_tree_writer_t, classifier, tlv_classifier_t);
CHECK_MEMBER(tlv_tree_writer_t, frames, tlv_frame_t *);
CHECK_MEMBER(tlv_tree_writer_t, frame_capacity, size_t);
CHECK_MEMBER(tlv_tree_writer_t, depth, size_t);
CHECK_MEMBER(tlv_allocator_t, allocate, tlv_allocate_fn_t);
CHECK_MEMBER(tlv_allocator_t, release, tlv_release_fn_t);
CHECK_MEMBER(tlv_allocator_t, context, void *);
CHECK_MEMBER(tlv_document_options_t, format, tlv_fixed_format_t);
CHECK_MEMBER(tlv_document_options_t, classifier, tlv_classifier_t);
CHECK_MEMBER(tlv_document_options_t, allocator, const tlv_allocator_t *);
CHECK_MEMBER(tlv_document_options_t, max_depth, size_t);
CHECK_MEMBER(tlv_document_options_t, max_nodes, size_t);
CHECK_MEMBER(tlv_document_options_t, max_size, size_t);
CHECK_MEMBER(tlv_document_options_t, flags, uint32_t);
CHECK_MEMBER(tlv_source_location_t, offset, size_t);
CHECK_MEMBER(tlv_source_location_t, size, size_t);
#undef CHECK_MEMBER

static_assert(TLV_ERR_NESTING == 7 && TLV_ERR_DEPTH == 15);
static_assert(TLV_ERR_ALLOCATION == 12 && TLV_ERR_LIMIT == 13);
static_assert(TLV_KIND_PRIMITIVE == 0 && TLV_KIND_CONSTRUCTED == 1);
static_assert(TLV_EVENT_BEGIN == 1 && TLV_EVENT_ELEMENT == 2 && TLV_EVENT_END == 3);
static_assert(TLV_DOCUMENT_SOURCE_LOCATIONS == 1);

// CI ABI profiles: x86-64 with eight-byte pointers, and Win32 with MSVC packing.
#if defined(_M_X64) || (defined(__x86_64__) && !defined(__ILP32__)) || defined(_M_IX86)
namespace {
#ifdef _M_IX86
constexpr std::size_t word = 4;
#else
constexpr std::size_t word = 8;
#endif

template<typename T> constexpr bool layout(std::size_t size, std::size_t alignment)
{
    return sizeof(T) == size && alignof(T) == alignment;
}

static_assert(layout<tlv_kind_t>(4, 4) && layout<tlv_event_kind_t>(4, 4));
static_assert(layout<tlv_document_flag_t>(4, 4));
static_assert(layout<tlv_classify_fn_t>(word, word));
static_assert(layout<tlv_classifier_t>(2 * word, word));
static_assert(offsetof(tlv_classifier_t, classify) == 0 &&
              offsetof(tlv_classifier_t, context) == word);
static_assert(layout<tlv_frame_t>(2 * word, word));
static_assert(offsetof(tlv_frame_t, start) == 0 && offsetof(tlv_frame_t, end) == word);

// The element contains a 64-bit count, so Win32 pads it to an eight-byte offset.
constexpr std::size_t event_element = word == 8 ? 24 : 16;
static_assert(layout<tlv_event_t>(event_element + sizeof(tlv_element_t), 8));
static_assert(offsetof(tlv_event_t, kind) == 0 && offsetof(tlv_event_t, depth) == word);
static_assert(offsetof(tlv_event_t, offset) == 2 * word &&
              offsetof(tlv_event_t, element) == event_element);

// The leading members match tlv_reader_t. The classifier and workspace follow.
static_assert(layout<tlv_tree_reader_t>(11 * word, word));
static_assert(offsetof(tlv_tree_reader_t, data) == 0 && offsetof(tlv_tree_reader_t, size) == word);
static_assert(offsetof(tlv_tree_reader_t, pos) == 2 * word &&
              offsetof(tlv_tree_reader_t, format) == 3 * word);
static_assert(offsetof(tlv_tree_reader_t, classifier) == 6 * word &&
              offsetof(tlv_tree_reader_t, frames) == 8 * word);
static_assert(offsetof(tlv_tree_reader_t, capacity) == 9 * word &&
              offsetof(tlv_tree_reader_t, depth) == 10 * word);

static_assert(layout<tlv_tree_writer_t>(11 * word, word));
static_assert(offsetof(tlv_tree_writer_t, data) == 0 &&
              offsetof(tlv_tree_writer_t, capacity) == word);
static_assert(offsetof(tlv_tree_writer_t, pos) == 2 * word &&
              offsetof(tlv_tree_writer_t, format) == 3 * word);
static_assert(offsetof(tlv_tree_writer_t, classifier) == 6 * word &&
              offsetof(tlv_tree_writer_t, frames) == 8 * word);
static_assert(offsetof(tlv_tree_writer_t, frame_capacity) == 9 * word &&
              offsetof(tlv_tree_writer_t, depth) == 10 * word);

static_assert(layout<tlv_allocator_t>(3 * word, word));
static_assert(offsetof(tlv_allocator_t, allocate) == 0 &&
              offsetof(tlv_allocator_t, release) == word &&
              offsetof(tlv_allocator_t, context) == 2 * word);

// The format and classifier occupy five words. A pointer, three limits and
// the flags follow. x86-64 pads the flags to a whole word.
static_assert(layout<tlv_document_options_t>(10 * word, word));
static_assert(offsetof(tlv_document_options_t, format) == 0 &&
              offsetof(tlv_document_options_t, classifier) == 3 * word);
static_assert(offsetof(tlv_document_options_t, allocator) == 5 * word &&
              offsetof(tlv_document_options_t, max_depth) == 6 * word);
static_assert(offsetof(tlv_document_options_t, max_nodes) == 7 * word &&
              offsetof(tlv_document_options_t, max_size) == 8 * word);
static_assert(offsetof(tlv_document_options_t, flags) == 9 * word);

static_assert(layout<tlv_source_location_t>(2 * word, word));
static_assert(offsetof(tlv_source_location_t, offset) == 0 &&
              offsetof(tlv_source_location_t, size) == word);
} // namespace
#endif
