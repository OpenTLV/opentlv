// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "structure.hpp"

#include <algorithm>

namespace opentlv_bench::tree {
namespace {

constexpr uint8_t container_tag[] = {0x80, 0x01};
constexpr uint8_t leaf_tag[] = {0x00, 0xa7};
constexpr uint8_t payload[] = {0x00, 0xff, 0x80};
constexpr size_t header_size = 4; // two-byte tag and two-byte big-endian length
constexpr size_t leaf_size = header_size + sizeof payload;

const char *operation_name(operation op)
{
    switch (op) {
    case operation::flat_read:
        return "flat-read";
    case operation::flat_write:
        return "flat-write";
    case operation::tree_read:
        return "tree-read";
    case operation::tree_write:
        return "tree-write";
    case operation::tree_skip:
        return "tree-skip";
    }
    return "unknown";
}

const char *shape_name(shape form)
{
    switch (form) {
    case shape::flat:
        return "flat";
    case shape::wide:
        return "wide";
    case shape::chain:
        return "chain";
    }
    return "unknown";
}

bool is_flat(operation op)
{
    return op == operation::flat_read || op == operation::flat_write;
}

bool is_reader(operation op)
{
    return op == operation::flat_read || op == operation::tree_read || op == operation::tree_skip;
}

bool same_event(const opentlv_event_t &a, const opentlv_event_t &b)
{
    return a.kind == b.kind && a.depth == b.depth && a.offset == b.offset &&
           a.element.tag.data == b.element.tag.data && a.element.tag.size == b.element.tag.size &&
           a.element.value.data == b.element.value.data &&
           a.element.value.size == b.element.value.size;
}

void append_header(std::vector<uint8_t> &wire, const uint8_t *tag, size_t length)
{
    wire.insert(wire.end(), tag, tag + 2);
    wire.push_back(static_cast<uint8_t>(length >> 8));
    wire.push_back(static_cast<uint8_t>(length));
}

} // namespace

std::string workload::id() const
{
    return std::string("v1/") + operation_name(op) + "/" + shape_name(form) + std::to_string(count);
}

std::vector<workload> workloads()
{
    std::vector<workload> cases{
        {operation::flat_read, shape::flat, 64}, {operation::flat_write, shape::flat, 64},
        {operation::tree_read, shape::flat, 64}, {operation::tree_write, shape::flat, 64},
        {operation::tree_read, shape::wide, 64}, {operation::tree_write, shape::wide, 64},
        {operation::tree_skip, shape::wide, 64},
    };
    for (size_t depth : {1u, 4u, 16u, 64u}) {
        cases.push_back({operation::tree_read, shape::chain, depth});
        cases.push_back({operation::tree_write, shape::chain, depth});
    }
    return cases;
}

opentlv_result_t classify(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    *kind = (tag->data[0] & 0x80) ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

fixture::fixture(const workload &entry)
    : entry_(entry), format_{{sizeof container_tag}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}
{
    // Lay out the bytes first. Events point into the final buffer.
    struct node {
        opentlv_event_kind_t kind;
        size_t depth;
        size_t offset;
        size_t value_size;
    };
    std::vector<node> nodes;
    const auto leaf = [&](size_t depth) {
        nodes.push_back({OPENTLV_EVENT_KIND_ELEMENT, depth, wire_.size(), sizeof payload});
        append_header(wire_, leaf_tag, sizeof payload);
        wire_.insert(wire_.end(), payload, payload + sizeof payload);
    };
    const size_t count = entry.count;
    switch (entry.form) {
    case shape::flat:
        for (size_t i = 0; i < count; ++i) {
            leaf(0);
        }
        break;
    case shape::wide:
        nodes.push_back({OPENTLV_EVENT_KIND_BEGIN, 0, 0, count * leaf_size});
        append_header(wire_, container_tag, count * leaf_size);
        for (size_t i = 0; i < count; ++i) {
            leaf(1);
        }
        nodes.push_back({OPENTLV_EVENT_KIND_END, 0, 0, count * leaf_size});
        frames_ = 1;
        break;
    case shape::chain:
        for (size_t i = 0; i < count; ++i) {
            const size_t length = header_size * (count - 1 - i) + leaf_size;
            nodes.push_back({OPENTLV_EVENT_KIND_BEGIN, i, wire_.size(), length});
            append_header(wire_, container_tag, length);
        }
        leaf(count);
        for (size_t i = count; i-- > 0;) {
            node end = nodes[i];
            end.kind = OPENTLV_EVENT_KIND_END;
            nodes.push_back(end);
        }
        frames_ = count;
        break;
    }
    for (const auto &n : nodes) {
        const uint8_t *start = wire_.data() + n.offset;
        events_.push_back({n.kind,
                           n.depth,
                           n.offset,
                           {{start, sizeof container_tag}, {start + header_size, n.value_size}}});
    }
}

size_t fixture::processed() const
{
    return entry_.op == operation::tree_skip ? 2 : events_.size();
}

std::string fixture::validate(const observation &seen,
                              const std::vector<opentlv_event_t> &published,
                              const std::vector<uint8_t> &output) const
{
    const bool reader = is_reader(entry_.op);
    const opentlv_result_t result = reader ? OPENTLV_END : OPENTLV_OK;
    if (seen.result != result)
        return "result";
    if (seen.events != processed())
        return "event count";
    if (seen.position != wire_.size())
        return "cursor position";
    if (seen.depth != 0)
        return "open depth";
    if (!published.empty()) {
        std::vector<opentlv_event_t> expected = events_;
        if (entry_.op == operation::tree_skip) {
            expected = {events_.front(), events_.back()};
        }
        if (!std::equal(published.begin(), published.end(), expected.begin(), expected.end(),
                        same_event))
            return "published events";
    }
    if (output.size() <= wire_.size())
        return "destination size";
    // Readers leave the destination untouched. Writers fill it with the stream.
    const auto written = output.begin() + static_cast<std::ptrdiff_t>(wire_.size());
    if (!reader && !std::equal(output.begin(), written, wire_.begin()))
        return "wire bytes";
    const auto guarded = reader ? output.begin() : written;
    if (!std::all_of(guarded, output.end(), [](uint8_t b) { return b == 0xcc; }))
        return "destination guard";
    return {};
}

c_runner::c_runner(const fixture &data, uint8_t *output, const limits &bounds,
                   opentlv_diagnostic_t *details)
    : data_(data), input_(bounds.input ? bounds.input : data.wire().data()),
      input_size_(bounds.input ? bounds.input_size : data.wire().size()), output_(output),
      output_size_(bounds.output_size == SIZE_MAX ? data.wire().size() : bounds.output_size),
      details_(details), classifier_{classify, nullptr},
      frames_(bounds.frames == SIZE_MAX ? data.frames() : bounds.frames)
{
    for (const auto &event : data.events()) {
        elements_.push_back(event.element);
    }
}

opentlv_result_t c_runner::reset()
{
    const opentlv_fixed_format_t &format = data_.format();
    switch (data_.entry().op) {
    case operation::flat_read:
        return opentlv_reader_init(&reader_, input_, input_size_, &format);
    case operation::flat_write:
        return opentlv_writer_init(&writer_, output_, output_size_, &format);
    case operation::tree_read:
    case operation::tree_skip:
        return opentlv_tree_reader_init(&tree_reader_, input_, input_size_, &format, &classifier_,
                                        frames_.data(), frames_.size());
    case operation::tree_write:
        return opentlv_tree_writer_init(&tree_writer_, output_, output_size_, &format, &classifier_,
                                        frames_.data(), frames_.size());
    }
    return OPENTLV_ERR_INVALID_ARG;
}

observation c_runner::run(std::vector<opentlv_event_t> *published)
{
    observation seen;
    seen.events = 0;
    seen.depth = 0;
    opentlv_event_t event;
    switch (data_.entry().op) {
    case operation::flat_read: {
        size_t offset = reader_.pos;
        while ((seen.result = opentlv_reader_next_with_diagnostic(&reader_, &event.element,
                                                                  details_)) == OPENTLV_OK) {
            if (published) {
                published->push_back({OPENTLV_EVENT_KIND_ELEMENT, 0, offset, event.element});
            }
            ++seen.events;
            offset = reader_.pos;
        }
        seen.position = reader_.pos;
        break;
    }
    case operation::flat_write:
        seen.result = OPENTLV_OK;
        for (const auto &element : elements_) {
            seen.result = opentlv_writer_write_with_diagnostic(&writer_, &element, details_);
            if (seen.result != OPENTLV_OK) {
                break;
            }
            ++seen.events;
        }
        seen.position = writer_.pos;
        break;
    case operation::tree_read:
    case operation::tree_skip:
        while ((seen.result = opentlv_tree_reader_next_with_diagnostic(&tree_reader_, &event,
                                                                       details_)) == OPENTLV_OK) {
            if (published) {
                published->push_back(event);
            }
            ++seen.events;
            if (data_.entry().op == operation::tree_skip &&
                event.kind == OPENTLV_EVENT_KIND_BEGIN &&
                (seen.result = opentlv_tree_reader_skip(&tree_reader_)) != OPENTLV_OK) {
                break;
            }
        }
        seen.position = tree_reader_.pos;
        seen.depth = tree_reader_.depth;
        break;
    case operation::tree_write:
        seen.result = OPENTLV_OK;
        for (const auto &next : data_.events()) {
            seen.result = opentlv_tree_writer_write_with_diagnostic(&tree_writer_, &next, details_);
            if (seen.result != OPENTLV_OK) {
                break;
            }
            ++seen.events;
        }
        if (seen.result == OPENTLV_OK) {
            seen.result = opentlv_tree_writer_finish(&tree_writer_);
        }
        seen.position = tree_writer_.pos;
        seen.depth = tree_writer_.depth;
        break;
    }
    return seen;
}

opentlv::result cpp_runner::policy::operator()(opentlv::tag_view tag,
                                               opentlv::kind &role) const noexcept
{
    role = (tag.data[0] & 0x80) ? opentlv::kind::constructed : opentlv::kind::primitive;
    return opentlv::result::ok;
}

cpp_runner::cpp_runner(const fixture &data, uint8_t *output, const limits &bounds,
                       opentlv::diagnostic *details)
    : data_(data), format_(opentlv::from_c(data.format())),
      input_{bounds.input ? bounds.input : data.wire().data(),
             bounds.input ? bounds.input_size : data.wire().size()},
      output_{output, bounds.output_size == SIZE_MAX ? data.wire().size() : bounds.output_size},
      details_(details), frames_(bounds.frames == SIZE_MAX ? data.frames() : bounds.frames)
{
    for (const auto &event : data.events()) {
        elements_.push_back(opentlv::from_c(event.element));
        events_.push_back(opentlv::from_c(event));
    }
}

opentlv_result_t cpp_runner::reset()
{
    const opentlv::frame_workspace workspace{frames_.data(), frames_.size()};
    switch (data_.entry().op) {
    case operation::flat_read:
        return opentlv::to_c(reader_.init(format_, input_));
    case operation::flat_write:
        return opentlv::to_c(writer_.init(format_, output_));
    case operation::tree_read:
    case operation::tree_skip:
        return opentlv::to_c(tree_reader_.init(format_, input_, classifier_, workspace));
    case operation::tree_write:
        return opentlv::to_c(tree_writer_.init(format_, output_, classifier_, workspace));
    }
    return OPENTLV_ERR_INVALID_ARG;
}

observation cpp_runner::run(std::vector<opentlv_event_t> *published)
{
    observation seen;
    seen.events = 0;
    seen.depth = 0;
    opentlv::result result = opentlv::result::ok;
    switch (data_.entry().op) {
    case operation::flat_read: {
        opentlv::element_view element;
        size_t offset = reader_.position();
        while ((result = reader_.next(element, details_)) == opentlv::result::ok) {
            if (published) {
                published->push_back(
                    {OPENTLV_EVENT_KIND_ELEMENT, 0, offset, opentlv::to_c(element)});
            }
            ++seen.events;
            offset = reader_.position();
        }
        seen.position = reader_.position();
        break;
    }
    case operation::flat_write:
        for (const auto &element : elements_) {
            if ((result = writer_.write(element, details_)) != opentlv::result::ok) {
                break;
            }
            ++seen.events;
        }
        seen.position = writer_.position();
        break;
    case operation::tree_read:
    case operation::tree_skip: {
        opentlv::event event;
        while ((result = tree_reader_.next(event, details_)) == opentlv::result::ok) {
            if (published) {
                published->push_back(opentlv::to_c(event));
            }
            ++seen.events;
            if (data_.entry().op == operation::tree_skip &&
                event.kind == opentlv::event_kind::begin &&
                (result = tree_reader_.skip()) != opentlv::result::ok) {
                break;
            }
        }
        seen.position = tree_reader_.position();
        seen.depth = tree_reader_.depth();
        break;
    }
    case operation::tree_write:
        for (const auto &next : events_) {
            if ((result = tree_writer_.write(next, details_)) != opentlv::result::ok) {
                break;
            }
            ++seen.events;
        }
        if (result == opentlv::result::ok) {
            result = tree_writer_.finish();
        }
        seen.position = tree_writer_.position();
        seen.depth = tree_writer_.depth();
        break;
    }
    seen.result = opentlv::to_c(result);
    return seen;
}

} // namespace opentlv_bench::tree
