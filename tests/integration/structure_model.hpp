#ifndef OPENTLV_TEST_INTEGRATION_STRUCTURE_MODEL_HPP
#define OPENTLV_TEST_INTEGRATION_STRUCTURE_MODEL_HPP

// Executable statement of the structural contract in docs/structural-io.md.
// The Tree Reader and Tree Writer must publish and accept the same events as
// these models for every vector. The models decode lengths independently of
// Core and use tlv_classify, so classification follows the production rules.

#include <opentlv/core/diagnostic.h>
#include <opentlv/core/structure.h>
#include <opentlv/core/formats/fixed.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace structure_model {

// Constructed tags 20 and 21, as in the documented example.
inline tlv_result_t classify_containers(void *, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    const bool constructed = tag->size == 1 && (tag->data[0] == 0x20 || tag->data[0] == 0x21);
    *kind = constructed ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE;
    return TLV_OK;
}

inline tlv_result_t classify_primitive(void *, const tlv_tag_t *, tlv_kind_t *kind)
{
    *kind = TLV_KIND_PRIMITIVE;
    return TLV_OK;
}

inline uint64_t decode_length(const uint8_t *field, const tlv_fixed_length_t &length)
{
    uint64_t count = 0;
    for (size_t i = 0; i < length.size; ++i) {
        const size_t index =
            length.byte_order == TLV_BYTE_ORDER_BIG_ENDIAN ? i : length.size - 1 - i;
        count = (count << 8) | field[index];
    }
    return count;
}

inline void encode_length(uint64_t count, const tlv_fixed_length_t &length, uint8_t *field)
{
    for (size_t i = 0; i < length.size; ++i) {
        const size_t index =
            length.byte_order == TLV_BYTE_ORDER_LITTLE_ENDIAN ? i : length.size - 1 - i;
        field[index] = static_cast<uint8_t>(count >> (8 * i));
    }
}

inline uint64_t length_limit(const tlv_fixed_length_t &length)
{
    return length.size == 8 ? UINT64_MAX : (uint64_t{1} << (8 * length.size)) - 1;
}

inline size_t header_size(const tlv_fixed_format_t &format)
{
    return format.identifier.size + format.length.size;
}

// Events published before the terminal result, which is TLV_END on success.
struct trace {
    std::vector<tlv_event_t> events;
    tlv_result_t result = TLV_END;
    tlv_diagnostic_t diagnostic{TLV_END, TLV_FIELD_NONE, 0, 0, 0};
};

// Tree Reader contract over one complete input with a workspace of `capacity`
// frames. Each call of next reads one event and classifies only that event's
// element. It returns TLV_OK with the event, or the terminal result, which is
// TLV_END on success, with its diagnostic. The caller stops at the terminal
// result.
class reader {
public:
    reader(const std::vector<uint8_t> &input, const tlv_fixed_format_t &format,
           const tlv_classifier_t &classifier, size_t capacity)
        : input_(input), format_(format), classifier_(classifier), capacity_(capacity)
    {
    }

    tlv_result_t next(tlv_event_t &event, tlv_diagnostic_t &diagnostic)
    {
        const uint8_t *data = input_.data();
        const size_t tag_size = format_.identifier.size;
        const size_t header = header_size(format_);
        const auto stop = [&diagnostic](tlv_result_t result, tlv_field_t field, size_t offset,
                                        uintmax_t required, uintmax_t available) {
            diagnostic = {result, field, offset, required, available};
            return result;
        };
        if (!frames_.empty() && pos_ == frames_.back().end) {
            // A frame's two offsets are enough to repeat the BEGIN at its END.
            const tlv_frame_t frame = frames_.back();
            frames_.pop_back();
            const tlv_element_t element{
                {data + frame.start, tag_size},
                {data + frame.start + header, frame.end - frame.start - header}};
            event = {TLV_EVENT_END, frames_.size(), frame.start, element};
            return TLV_OK;
        }
        const size_t limit = frames_.empty() ? input_.size() : frames_.back().end;
        if (pos_ == limit) {
            return stop(TLV_END, TLV_FIELD_NONE, 0, 0, 0);
        }
        // More input can complete a root, but never a child of a complete parent.
        const tlv_result_t incomplete = frames_.empty() ? TLV_ERR_TRUNCATED : TLV_ERR_NESTING;
        const size_t remaining = limit - pos_;
        if (remaining < tag_size) {
            return stop(incomplete, TLV_FIELD_TAG, pos_, tag_size, remaining);
        }
        if (remaining < header) {
            return stop(incomplete, TLV_FIELD_LENGTH, pos_ + tag_size, format_.length.size,
                        remaining - tag_size);
        }
        const uint64_t length = decode_length(data + pos_ + tag_size, format_.length);
        if (length > remaining - header) {
            return stop(incomplete, TLV_FIELD_VALUE, pos_ + header, length, remaining - header);
        }
        const tlv_element_t element{{data + pos_, tag_size}, {data + pos_ + header, length}};
        tlv_kind_t kind = TLV_KIND_PRIMITIVE;
        const tlv_result_t classified = tlv_classify(&classifier_, &element.tag, &kind);
        if (classified != TLV_OK) {
            return stop(classified, TLV_FIELD_NONE, 0, 0, 0);
        }
        const size_t end = pos_ + header + static_cast<size_t>(length);
        if (kind == TLV_KIND_PRIMITIVE) {
            event = {TLV_EVENT_ELEMENT, frames_.size(), pos_, element};
            pos_ = end;
            return TLV_OK;
        }
        if (frames_.size() == capacity_) {
            return stop(TLV_ERR_DEPTH, TLV_FIELD_NONE, 0, 0, 0);
        }
        event = {TLV_EVENT_BEGIN, frames_.size(), pos_, element};
        frames_.push_back({pos_, end});
        pos_ += header;
        return TLV_OK;
    }

private:
    const std::vector<uint8_t> &input_;
    tlv_fixed_format_t format_;
    tlv_classifier_t classifier_;
    size_t capacity_;
    std::vector<tlv_frame_t> frames_;
    size_t pos_ = 0;
};

// Every event of one complete input, up to the terminal result.
inline trace read(const std::vector<uint8_t> &input, const tlv_fixed_format_t &format,
                  const tlv_classifier_t &classifier, size_t capacity)
{
    trace out;
    reader events(input, format, classifier, capacity);
    tlv_event_t event{};
    while ((out.result = events.next(event, out.diagnostic)) == TLV_OK) {
        out.events.push_back(event);
    }
    return out;
}

// Bytes committed before the failing event, which is events.size() on success.
// The model fills the length field of an open element with zeros. The contract
// leaves that field unspecified until the matching END.
struct encoding {
    std::vector<uint8_t> bytes;
    tlv_result_t result = TLV_OK;
    size_t failed = 0;
};

// Tree Writer contract with unlimited output and a workspace of `capacity`
// frames, followed by finalization. Depth, offset, a BEGIN value and the
// element of an END are reader outputs and are ignored.
inline encoding write(const std::vector<tlv_event_t> &events, const tlv_fixed_format_t &format,
                      const tlv_classifier_t &classifier, size_t capacity)
{
    encoding out;
    const size_t header = header_size(format);
    const uint64_t limit = length_limit(format.length);
    std::vector<tlv_frame_t> frames;
    for (out.failed = 0; out.failed < events.size(); ++out.failed) {
        const tlv_event_t &event = events[out.failed];
        if (event.kind == TLV_EVENT_END) {
            if (frames.empty()) {
                out.result = TLV_ERR_INVALID_ARG;
                return out;
            }
            const size_t value_start = frames.back().start + header;
            encode_length(out.bytes.size() - value_start, format.length,
                          out.bytes.data() + frames.back().start + format.identifier.size);
            frames.pop_back();
            continue;
        }
        if (event.kind != TLV_EVENT_BEGIN && event.kind != TLV_EVENT_ELEMENT) {
            out.result = TLV_ERR_INVALID_ARG;
            return out;
        }
        const bool begin = event.kind == TLV_EVENT_BEGIN;
        const tlv_element_t &element = event.element;
        if (element.tag.size != format.identifier.size) {
            out.result = TLV_ERR_INVALID_TAG_SIZE;
            return out;
        }
        if (!begin && element.value.size > limit) {
            out.result = TLV_ERR_INVALID_LENGTH;
            return out;
        }
        tlv_kind_t kind = TLV_KIND_PRIMITIVE;
        out.result = tlv_classify(&classifier, &element.tag, &kind);
        if (out.result != TLV_OK) {
            return out;
        }
        if (begin != (kind == TLV_KIND_CONSTRUCTED)) {
            out.result = TLV_ERR_INVALID_ARG;
            return out;
        }
        if (begin && frames.size() == capacity) {
            out.result = TLV_ERR_DEPTH;
            return out;
        }
        const size_t value = begin ? 0 : static_cast<size_t>(element.value.size);
        // The outermost open element has the longest value, so it alone is checked.
        if (!frames.empty() &&
            out.bytes.size() + header + value - (frames.front().start + header) > limit) {
            out.result = TLV_ERR_INVALID_LENGTH;
            return out;
        }
        const size_t start = out.bytes.size();
        out.bytes.insert(out.bytes.end(), element.tag.data, element.tag.data + element.tag.size);
        out.bytes.resize(start + header);
        if (begin) {
            frames.push_back({start, 0});
        } else {
            encode_length(element.value.size, format.length,
                          out.bytes.data() + start + format.identifier.size);
            out.bytes.insert(out.bytes.end(), element.value.data, element.value.data + value);
        }
    }
    // Finalization requires every BEGIN to be closed.
    out.result = frames.empty() ? TLV_OK : TLV_ERR_INVALID_ARG;
    return out;
}

} // namespace structure_model

#endif
