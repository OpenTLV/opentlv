#include "../integration/structure_model.hpp"
#include "check.h"

#include <opentlv/io/reader/tree_reader.h>
#include <opentlv/io/writer/tree_writer.h>
#include <opentlv/io/writer/tree_writer.hpp>

#include <algorithm>
#include <cstring>
#include <deque>
#include <vector>

namespace {

constexpr size_t max_input = 1024;
constexpr size_t max_frames = 7;
constexpr size_t max_output = 2048;
constexpr uint8_t guard = 0xA5;
constexpr opentlv_result_t unassigned = static_cast<opentlv_result_t>(2);

// Bit 0x80 of the first tag byte marks a constructed tag. With rejection
// enabled, a first byte of 0xFF fails with a code OpenTLV does not assign.
opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    if (*static_cast<const bool *>(context) && tag->data[0] == 0xFF) {
        return unassigned;
    }
    *kind = (tag->data[0] & 0x80) ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

struct script {
    opentlv_fixed_format_t format{};
    std::deque<std::vector<uint8_t>> storage;
    std::vector<opentlv_event_t> events;
};

class input {
public:
    input(const uint8_t *data, size_t size) : data_(data), size_(size) {}
    bool empty() const { return pos_ == size_; }
    size_t remaining() const { return size_ - pos_; }
    uint8_t byte() { return data_[pos_++]; }
    const uint8_t *take(size_t count)
    {
        const uint8_t *start = data_ + pos_;
        pos_ += count;
        return start;
    }

private:
    const uint8_t *data_;
    size_t size_;
    size_t pos_ = 0;
};

// Each operation byte selects an event. Bits 0-1: BEGIN, ELEMENT, END or the
// invalid kind 0. A larger value would be outside the C++ enumeration's range.
// Bit 5 swaps the tag's classification, bit 6 adds a tag byte, and bits 3 and
// 4 together declare a payload one byte beyond the length field. The tag
// bytes and an ELEMENT's payload size and bytes follow.
void parse_events(input &in, script &out)
{
    const size_t tag_size = out.format.identifier.size;
    const uint64_t limit = structure_model::length_limit(out.format.length);
    while (!in.empty() && out.events.size() < 256) {
        const uint8_t op = in.byte();
        opentlv_event_t event{OPENTLV_EVENT_KIND_END, op, 3u * op, {{nullptr, 99}, {nullptr, 77}}};
        switch (op & 3) {
        case 0:
            event.kind = OPENTLV_EVENT_KIND_BEGIN;
            break;
        case 1:
            event.kind = OPENTLV_EVENT_KIND_ELEMENT;
            break;
        case 2:
            event.kind = OPENTLV_EVENT_KIND_END;
            break;
        default:
            event.kind = static_cast<opentlv_event_kind_t>(0);
            break;
        }
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN || event.kind == OPENTLV_EVENT_KIND_ELEMENT) {
            const size_t size = tag_size + ((op & 0x40) ? 1 : 0);
            if (in.remaining() < size) {
                return;
            }
            const uint8_t *bytes = in.take(size);
            auto &tag = out.storage.emplace_back(bytes, bytes + size);
            const bool constructed = (event.kind == OPENTLV_EVENT_KIND_BEGIN) != ((op & 0x20) != 0);
            tag[0] = constructed ? (tag[0] | 0x80) : (tag[0] & 0x7F);
            event.element.tag = {tag.data(), tag.size()};
        }
        if (event.kind == OPENTLV_EVENT_KIND_ELEMENT) {
            if (in.empty()) {
                return;
            }
            const size_t declared = in.byte();
            const size_t count = std::min(declared, in.remaining());
            event.element.value = {in.take(count), count};
            // The writer rejects the declared size before reading the payload.
            if ((op & 0x18) == 0x18 && limit < UINT64_MAX) {
                event.element.value.size = limit + 1;
            }
        }
        out.events.push_back(event);
    }
}

size_t append_size(const opentlv_fixed_format_t &format, const opentlv_event_t &event)
{
    const size_t header = structure_model::header_size(format);
    if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
        return header;
    }
    return event.kind == OPENTLV_EVENT_KIND_ELEMENT
               ? header + static_cast<size_t>(event.element.value.size)
               : 0;
}

// Read the encoded stream back and compare each event with the written one.
void check_read_back(const uint8_t *data, size_t size, const script &in,
                     const opentlv_classifier_t &classifier, size_t capacity)
{
    opentlv_frame_t frames[max_frames];
    opentlv_tree_reader_t reader;
    CHECK(opentlv_tree_reader_init(&reader, data, size, &in.format, &classifier, frames,
                                   capacity) == OPENTLV_OK);
    opentlv_event_t event;
    size_t index = 0;
    opentlv_result_t result;
    while ((result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK) {
        CHECK(index < in.events.size());
        const opentlv_event_t &written = in.events[index++];
        CHECK(event.kind == written.kind);
        if (event.kind != OPENTLV_EVENT_KIND_END) {
            CHECK(std::memcmp(event.element.tag.data, written.element.tag.data,
                              written.element.tag.size) == 0);
        }
        if (event.kind == OPENTLV_EVENT_KIND_ELEMENT) {
            const auto count = static_cast<size_t>(written.element.value.size);
            CHECK(event.element.value.size == count);
            CHECK(count == 0 ||
                  std::memcmp(event.element.value.data, written.element.value.data, count) == 0);
        }
    }
    CHECK(result == OPENTLV_END && index == in.events.size());
}

} // namespace

// Input: tag width selector, length width selector, flags, workspace capacity,
// output capacity selector, then the operations parsed by parse_events.
// Flags: bit 0 selects little-endian lengths, bit 1 lets the classifier reject tag FF.
// Capacity selector 0 fits every successful event, 1 is one byte short, and
// 2 through 255 scale from zero to the whole test buffer.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 5 || size > max_input) {
        return 0;
    }
    script in;
    const opentlv_byte_order_t order =
        (data[2] & 1) ? OPENTLV_BYTE_ORDER_LITTLE_ENDIAN : OPENTLV_BYTE_ORDER_BIG_ENDIAN;
    in.format = {{1 + data[0] % 3u}, {1 + data[1] % 8u, order}};
    bool reject = (data[2] & 2) != 0;
    const opentlv_classifier_t classifier{classify, &reject};
    const size_t frame_capacity = data[3] % (max_frames + 1);
    input source(data + 5, size - 5);
    parse_events(source, in);

    // The model has unlimited output. Only the output capacity check follows its checks.
    const auto model = structure_model::write(in.events, in.format, classifier, frame_capacity);
    size_t needed = 0;
    for (size_t i = 0; i < model.failed; ++i) {
        needed += append_size(in.format, in.events[i]);
    }
    CHECK(needed == model.bytes.size());
    size_t capacity;
    if (data[4] == 0) {
        capacity = needed;
    } else if (data[4] == 1) {
        capacity = needed ? needed - 1 : 0;
    } else {
        capacity = (size_t)(data[4] - 2) * max_output / (UINT8_MAX - 2);
    }
    capacity = std::min(capacity, max_output);

    std::vector<uint8_t> output(max_output + 16, guard);
    opentlv_frame_t frames[max_frames + 1];
    for (auto &frame : frames) {
        frame = {SIZE_MAX, SIZE_MAX};
    }
    opentlv_tree_writer_t writer;
    CHECK(opentlv_tree_writer_init(&writer, output.data(), capacity, &in.format, &classifier,
                                   frames, frame_capacity) == OPENTLV_OK);
    // The C++17 writer receives every event that the C writer accepts.
    std::vector<uint8_t> cpp_output(output.size(), guard);
    opentlv::frame cpp_frames[max_frames];
    opentlv::tree_writer cpp;
    CHECK(cpp.init(opentlv::from_c(in.format), {cpp_output.data(), capacity},
                   opentlv::from_c(classifier),
                   {cpp_frames, frame_capacity}) == opentlv::result::ok);

    std::vector<size_t> open;
    size_t pos = 0;
    bool stopped = false;
    for (size_t i = 0; i < in.events.size() && !stopped; ++i) {
        const opentlv_event_t &event = in.events[i];
        const size_t step = append_size(in.format, event);
        opentlv_result_t expected = OPENTLV_OK;
        opentlv_diagnostic_t want{OPENTLV_OK, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0};
        if (i == model.failed) {
            expected = model.result;
            want.result = expected;
        } else if (step > capacity - pos) {
            expected = OPENTLV_ERR_BUFFER_TOO_SHORT;
            want = {expected, OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, pos, step, capacity - pos};
        }

        const opentlv_tree_writer_t before = writer;
        const std::vector<uint8_t> bytes = output;
        opentlv_frame_t saved[max_frames];
        std::memcpy(saved, frames, sizeof saved);
        opentlv_diagnostic_t diagnostic{};
        const opentlv_result_t result =
            opentlv_tree_writer_write_with_diagnostic(&writer, &event, &diagnostic);
        CHECK(result == expected);
        CHECK(diagnostic.result == want.result && diagnostic.field == want.field);
        CHECK(diagnostic.offset == want.offset && diagnostic.required == want.required);
        CHECK(diagnostic.available == want.available);
        const opentlv::result cpp_result = cpp.write(opentlv::from_c(event));
        CHECK(opentlv::to_c(cpp_result) == result && cpp.position() == writer.pos);
        if (result != OPENTLV_OK) {
            CHECK(writer.pos == before.pos && writer.depth == before.depth);
            CHECK(output == bytes && std::memcmp(frames, saved, sizeof saved) == 0);
            CHECK(opentlv_tree_writer_write(&writer, &event) == result && output == bytes);
            stopped = true;
            break;
        }
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            open.push_back(pos);
        } else if (event.kind == OPENTLV_EVENT_KIND_END) {
            open.pop_back();
        }
        pos += step;
        CHECK(writer.pos == pos && writer.depth == open.size());
    }

    const opentlv_result_t finished = opentlv_tree_writer_finish(&writer);
    CHECK(finished == (open.empty() ? OPENTLV_OK : OPENTLV_ERR_INVALID_ARG));
    CHECK(opentlv::to_c(cpp.finish()) == finished);
    if (!stopped) {
        CHECK(model.failed == in.events.size() && finished == model.result);
    }
    // Committed bytes match the model, except the unspecified lengths of open elements.
    CHECK(pos <= model.bytes.size());
    const auto committed = [&](const std::vector<uint8_t> &bytes) {
        std::vector<uint8_t> prefix(bytes.begin(), bytes.begin() + pos);
        for (const size_t start : open) {
            std::memset(prefix.data() + start + in.format.identifier.size, 0,
                        in.format.length.size);
        }
        return prefix;
    };
    CHECK(committed(model.bytes) == committed(output));
    CHECK(committed(cpp_output) == committed(output));
    for (size_t i = pos; i < output.size(); ++i) {
        CHECK(output[i] == guard && cpp_output[i] == guard);
    }
    CHECK(frames[frame_capacity].start == SIZE_MAX);
    if (!stopped && finished == OPENTLV_OK) {
        check_read_back(output.data(), pos, in, classifier, frame_capacity);
    }
    return 0;
}
