#include "../integration/structure_model.hpp"
#include "check.h"

#include <opentlv/io/reader/reader.h>
#include <opentlv/io/reader/tree_reader.h>
#include <opentlv/io/reader/tree_reader.hpp>
#include <opentlv/io/writer/tree_writer.h>

#include <cstring>
#include <vector>

namespace {

constexpr size_t max_input = 1024;
constexpr size_t max_frames = 7;
constexpr tlv_result_t unassigned = static_cast<tlv_result_t>(2);

// Bit 0x80 of the first tag byte marks a constructed tag. With rejection
// enabled, a first byte of 0xFF fails with a code OpenTLV does not assign.
tlv_result_t classify(void *context, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    if (*static_cast<const bool *>(context) && tag->data[0] == 0xFF) {
        return unassigned;
    }
    *kind = (tag->data[0] & 0x80) ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE;
    return TLV_OK;
}

bool same_event(const tlv_event_t &a, const tlv_event_t &b)
{
    return a.kind == b.kind && a.depth == b.depth && a.offset == b.offset &&
           a.element.tag.data == b.element.tag.data && a.element.tag.size == b.element.tag.size &&
           a.element.value.data == b.element.value.data &&
           a.element.value.size == b.element.value.size;
}

bool same_diagnostic(const tlv_diagnostic_t &a, const tlv_diagnostic_t &b)
{
    return a.result == b.result && a.field == b.field && a.offset == b.offset &&
           a.required == b.required && a.available == b.available;
}

bool same_frames(const tlv_frame_t *a, const tlv_frame_t *b, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (a[i].start != b[i].start || a[i].end != b[i].end) {
            return false;
        }
    }
    return true;
}

const tlv_event_t sentinel{TLV_EVENT_END, 77, 88, {{nullptr, 99}, {nullptr, 66}}};

// Read every event with the C cursor and compare each step with the model.
// A failing call must change nothing and fail the same way when repeated.
void check_c(const std::vector<uint8_t> &wire, const tlv_fixed_format_t &format,
             const tlv_classifier_t &classifier, size_t capacity,
             const structure_model::trace &model)
{
    tlv_frame_t frames[max_frames + 1];
    for (auto &frame : frames) {
        frame = {SIZE_MAX, SIZE_MAX};
    }
    tlv_tree_reader_t reader;
    CHECK(tlv_tree_reader_init(&reader, wire.data(), wire.size(), &format, &classifier, frames,
                               capacity) == TLV_OK);
    size_t index = 0;
    for (;;) {
        const tlv_tree_reader_t before = reader;
        tlv_frame_t saved[max_frames];
        std::memcpy(saved, frames, sizeof saved);
        tlv_event_t event = sentinel;
        tlv_diagnostic_t diagnostic{};
        const tlv_result_t result =
            tlv_tree_reader_next_with_diagnostic(&reader, &event, &diagnostic);
        if (result == TLV_OK) {
            CHECK(index < model.events.size());
            CHECK(same_event(event, model.events[index]));
            CHECK(diagnostic.result == TLV_OK && diagnostic.field == TLV_FIELD_NONE);
            CHECK(reader.depth <= capacity && reader.pos <= wire.size());
            ++index;
            continue;
        }
        CHECK(index == model.events.size());
        CHECK(result == model.result);
        CHECK(same_diagnostic(diagnostic, model.diagnostic));
        CHECK(same_event(event, sentinel));
        CHECK(reader.pos == before.pos && reader.depth == before.depth);
        CHECK(same_frames(frames, saved, max_frames));
        CHECK(tlv_tree_reader_next(&reader, &event) == result);
        CHECK(reader.pos == before.pos && same_event(event, sentinel));
        break;
    }
    // The workspace beyond the capacity is never written.
    CHECK(frames[capacity].start == SIZE_MAX && frames[capacity].end == SIZE_MAX);
}

// The C++17 cursor publishes the same events and result as C.
void check_cpp(const std::vector<uint8_t> &wire, const tlv_fixed_format_t &format,
               const tlv_classifier_t &classifier, size_t capacity,
               const structure_model::trace &model)
{
    namespace core = opentlv::core;
    core::frame frames[max_frames];
    opentlv::io::tree_reader reader;
    CHECK(reader.init(core::from_c(format), {wire.data(), wire.size()}, core::from_c(classifier),
                      {frames, capacity}) == core::result::ok);
    core::event event;
    core::result result;
    size_t index = 0;
    while ((result = reader.next(event)) == core::result::ok) {
        CHECK(index < model.events.size() && same_event(core::to_c(event), model.events[index]));
        ++index;
    }
    CHECK(index == model.events.size() && core::to_c(result) == model.result);
}

// Writing a complete traversal reproduces the input in an exactly sized buffer.
void check_round_trip(const std::vector<uint8_t> &wire, const tlv_fixed_format_t &format,
                      const tlv_classifier_t &classifier, size_t capacity,
                      const std::vector<tlv_event_t> &events)
{
    std::vector<uint8_t> output(wire.size() + 1, 0xA5);
    tlv_frame_t frames[max_frames];
    tlv_tree_writer_t writer;
    CHECK(tlv_tree_writer_init(&writer, output.data(), wire.size(), &format, &classifier, frames,
                               capacity) == TLV_OK);
    for (const auto &event : events) {
        CHECK(tlv_tree_writer_write(&writer, &event) == TLV_OK);
    }
    CHECK(tlv_tree_writer_finish(&writer) == TLV_OK && writer.pos == wire.size());
    CHECK(wire.empty() || std::memcmp(output.data(), wire.data(), wire.size()) == 0);
    CHECK(output[wire.size()] == 0xA5);
}

// Skipping after every BEGIN publishes only the roots, framed like the flat reader.
void check_skip(const std::vector<uint8_t> &wire, const tlv_fixed_format_t &format,
                const tlv_classifier_t &classifier, size_t capacity)
{
    tlv_frame_t frames[max_frames];
    tlv_tree_reader_t reader;
    CHECK(tlv_tree_reader_init(&reader, wire.data(), wire.size(), &format, &classifier, frames,
                               capacity) == TLV_OK);
    tlv_reader_t flat;
    CHECK(tlv_reader_init(&flat, wire.data(), wire.size(), &format) == TLV_OK);
    for (;;) {
        const size_t offset = flat.pos;
        tlv_element_t root;
        tlv_event_t event = sentinel;
        const tlv_result_t expected = tlv_reader_next(&flat, &root);
        tlv_result_t result = tlv_tree_reader_next(&reader, &event);
        if (expected != TLV_OK) {
            CHECK(result == expected && same_event(event, sentinel));
            return;
        }
        tlv_kind_t kind = TLV_KIND_PRIMITIVE;
        const tlv_result_t classified = tlv_classify(&classifier, &root.tag, &kind);
        if (classified != TLV_OK || (kind == TLV_KIND_CONSTRUCTED && capacity == 0)) {
            CHECK(result == (classified != TLV_OK ? classified : TLV_ERR_DEPTH));
            return;
        }
        const tlv_event_t published{
            kind == TLV_KIND_PRIMITIVE ? TLV_EVENT_ELEMENT : TLV_EVENT_BEGIN, 0, offset, root};
        CHECK(result == TLV_OK && same_event(event, published));
        if (kind == TLV_KIND_CONSTRUCTED) {
            CHECK(tlv_tree_reader_skip(&reader) == TLV_OK);
            CHECK(tlv_tree_reader_next(&reader, &event) == TLV_OK);
            CHECK(event.kind == TLV_EVENT_END && event.depth == 0 && event.offset == offset);
            CHECK(event.element.value.data == root.value.data);
            CHECK(event.element.value.size == root.value.size);
        }
        CHECK(reader.depth == 0 && reader.pos == flat.pos);
        CHECK(tlv_tree_reader_skip(&reader) == TLV_ERR_INVALID_ARG && reader.pos == flat.pos);
    }
}

} // namespace

// Input: tag width selector, length width selector, flags, workspace capacity, wire bytes.
// Flags: bit 0 selects little-endian lengths, bit 1 lets the classifier reject tag FF.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 4 || size > max_input) {
        return 0;
    }
    const tlv_byte_order_t order =
        (data[2] & 1) ? TLV_BYTE_ORDER_LITTLE_ENDIAN : TLV_BYTE_ORDER_BIG_ENDIAN;
    const tlv_fixed_format_t format{{1 + data[0] % 3u}, {1 + data[1] % 8u, order}};
    bool reject = (data[2] & 2) != 0;
    const tlv_classifier_t classifier{classify, &reject};
    const size_t capacity = data[3] % (max_frames + 1);
    // A separate allocation lets ASan detect any read beyond the wire bytes.
    const std::vector<uint8_t> wire(data + 4, data + size);

    const auto model = structure_model::read(wire, format, classifier, capacity);
    check_c(wire, format, classifier, capacity, model);
    check_cpp(wire, format, classifier, capacity, model);
    check_skip(wire, format, classifier, capacity);
    if (model.result == TLV_END) {
        check_round_trip(wire, format, classifier, capacity, model.events);
    }
    return 0;
}
