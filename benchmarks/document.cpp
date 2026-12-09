// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "document.hpp"

#include <algorithm>
#include <cstdlib>

namespace opentlv_bench::document {
namespace {

const char *operation_name(operation op)
{
    switch (op) {
    case operation::build:
        return "build";
    case operation::walk:
        return "walk";
    case operation::find:
        return "find";
    case operation::encode:
        return "encode";
    case operation::erase:
        return "erase";
    case operation::replace:
        return "replace";
    }
    return "unknown";
}

const char *shape_name(tree::shape form)
{
    switch (form) {
    case tree::shape::flat:
        return "flat";
    case tree::shape::wide:
        return "wide";
    case tree::shape::chain:
        return "chain";
    }
    return "unknown";
}

bool same_bytes(const uint8_t *a, const uint8_t *b, size_t size)
{
    return size == 0 || std::equal(a, a + size, b);
}

size_t count_nodes(const tree::fixture &stream)
{
    return static_cast<size_t>(
        std::count_if(stream.events().begin(), stream.events().end(),
                      [](const tlv_event_t &event) { return event.kind != TLV_EVENT_END; }));
}

size_t count_roots(const tree::fixture &stream)
{
    return static_cast<size_t>(
        std::count_if(stream.events().begin(), stream.events().end(), [](const tlv_event_t &event) {
            return event.kind != TLV_EVENT_END && event.depth == 0;
        }));
}

// The first primitive element of the stream, which replace inserts.
const tlv_element_t &leaf(const tree::fixture &stream)
{
    return std::find_if(stream.events().begin(), stream.events().end(),
                        [](const tlv_event_t &event) { return event.kind == TLV_EVENT_ELEMENT; })
        ->element;
}

// The stream's tree fits the limits exactly: its nesting, its nodes and its
// encoded size.
tlv_document_options_t options_for(const tree::fixture &stream, const tlv_allocator_t *allocator)
{
    return {stream.format(),     {tree::classify, nullptr}, allocator, stream.frames(),
            count_nodes(stream), stream.wire().size(),      0};
}

// Insert the stream's elements in document order. A container takes the
// place of the parent until its END event, which climbs back with
// tlv_document_parent, so building needs no storage of its own.
tlv_result_t build_tree(tlv_document_t *document, const tree::fixture &stream, size_t *inserted)
{
    const tlv_node_t *parent = nullptr;
    size_t count = 0;
    for (const auto &event : stream.events()) {
        tlv_result_t result;
        if (event.kind == TLV_EVENT_END) {
            result = tlv_document_parent(document, parent, &parent);
        } else if (event.kind == TLV_EVENT_BEGIN) {
            const tlv_element_t element{event.element.tag, {nullptr, 0}};
            result = tlv_document_insert(document, parent, nullptr, &element, &parent);
            ++count;
        } else {
            result = tlv_document_insert(document, parent, nullptr, &event.element, nullptr);
            ++count;
        }
        if (result != TLV_OK) {
            return result;
        }
    }
    *inserted = count;
    return TLV_OK;
}

// Visit every node in document order with its kind, element and depth,
// using only navigation, without recursion or storage.
template<class Visit> tlv_result_t preorder(const tlv_document_t *document, Visit visit)
{
    const tlv_node_t *node = nullptr;
    size_t depth = 0;
    tlv_result_t result = tlv_document_first_child(document, nullptr, &node);
    while (result == TLV_OK && node) {
        tlv_kind_t kind;
        tlv_element_t element;
        if ((result = tlv_document_kind(document, node, &kind)) != TLV_OK ||
            (result = tlv_document_element(document, node, &element)) != TLV_OK) {
            break;
        }
        visit(kind, element, depth);
        const tlv_node_t *next = nullptr;
        if (kind == TLV_KIND_CONSTRUCTED &&
            (result = tlv_document_first_child(document, node, &next)) != TLV_OK) {
            break;
        }
        if (next) {
            ++depth;
            node = next;
            continue;
        }
        while (node && (result = tlv_document_next_sibling(document, node, &next)) == TLV_OK &&
               !next) {
            if ((result = tlv_document_parent(document, node, &node)) != TLV_OK) {
                break;
            }
            depth -= node ? 1 : 0;
        }
        node = next;
    }
    return result;
}

// Compare the document's nodes with the stream's BEGIN and ELEMENT events:
// kind, depth and bytes, which the document must own rather than borrow.
std::string check_tree(const tlv_document_t *document, const tree::fixture &stream)
{
    std::vector<tlv_event_t> expected;
    for (const auto &event : stream.events()) {
        if (event.kind != TLV_EVENT_END) {
            expected.push_back(event);
        }
    }
    size_t index = 0;
    std::string failure;
    const auto result =
        preorder(document, [&](tlv_kind_t kind, const tlv_element_t &element, size_t depth) {
            if (!failure.empty()) {
                return;
            }
            if (index == expected.size()) {
                failure = "extra node";
                return;
            }
            const auto &event = expected[index++];
            const bool constructed = event.kind == TLV_EVENT_BEGIN;
            const size_t payload = constructed ? 0 : static_cast<size_t>(event.element.value.size);
            if (kind != (constructed ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE) ||
                depth != event.depth) {
                failure = "node kind or depth";
            } else if (element.tag.size != event.element.tag.size ||
                       !same_bytes(element.tag.data, event.element.tag.data, element.tag.size) ||
                       element.value.size != payload ||
                       !same_bytes(element.value.data, event.element.value.data, payload)) {
                failure = "node bytes";
            } else if (element.tag.data == event.element.tag.data) {
                failure = "borrowed tag";
            }
        });
    if (result != TLV_OK) {
        return "navigation";
    }
    if (failure.empty() && index != expected.size()) {
        return "missing node";
    }
    return failure;
}

uint64_t revision_of(const tlv_document_t *document)
{
    uint64_t revision = UINT64_MAX;
    return tlv_document_revision(document, &revision) == TLV_OK ? revision : UINT64_MAX;
}

} // namespace

std::string workload::id() const
{
    return std::string("v1/") + operation_name(op) + "/" + shape_name(form) + std::to_string(count);
}

std::vector<workload> workloads()
{
    std::vector<workload> cases;
    for (const auto op : {operation::build, operation::walk, operation::find, operation::encode,
                          operation::erase, operation::replace}) {
        cases.push_back({op, tree::shape::flat, 64});
        cases.push_back({op, tree::shape::wide, 64});
        for (size_t depth : {1u, 4u, 16u, 64u}) {
            cases.push_back({op, tree::shape::chain, depth});
        }
    }
    return cases;
}

void *counter::allocate(void *context, size_t size) noexcept
{
    auto &self = *static_cast<counter *>(context);
    ++self.requests;
    void *block = std::malloc(size);
    if (block) {
        ++self.blocks;
        self.bytes += size;
    }
    return block;
}

void counter::release(void *context, void *block, size_t size) noexcept
{
    auto &self = *static_cast<counter *>(context);
    --self.blocks;
    self.bytes -= size;
    std::free(block);
}

fixture::fixture(const workload &entry)
    : entry_(entry), stream_({tree::operation::tree_read, entry.form, entry.count}),
      nodes_(count_nodes(stream_))
{
    // Measure the storage of the empty and the built document.
    counter storage;
    const auto allocator = storage.allocator();
    const auto options = options_for(stream_, &allocator);
    tlv_document_t *document = nullptr;
    size_t inserted = 0;
    if (tlv_document_create(&options, &document) != TLV_OK) {
        failure_ = "document creation";
        return;
    }
    empty_bytes_ = storage.bytes;
    if (build_tree(document, stream_, &inserted) != TLV_OK || inserted != nodes_) {
        failure_ = "build";
    } else {
        failure_ = check_tree(document, stream_);
    }
    document_bytes_ = storage.bytes;
    document_blocks_ = storage.blocks;
    tlv_document_destroy(document);
    if (failure_.empty() && (storage.blocks != 0 || storage.bytes != 0)) {
        failure_ = "outstanding storage after destruction";
    }
}

std::string fixture::validate(const tlv_document_t *document, const observation &seen) const
{
    if (!failure_.empty())
        return failure_;
    if (!document)
        return "no document";
    if (seen.result != TLV_OK)
        return "result";
    const size_t roots = count_roots(stream_);
    switch (entry_.op) {
    case operation::build:
    case operation::walk:
    case operation::find:
    case operation::encode:
        if (seen.nodes != nodes_)
            return "node count";
        if ((entry_.op == operation::walk || entry_.op == operation::encode) &&
            seen.bytes != stream_.wire().size())
            return "encoded bytes";
        if (entry_.op == operation::encode &&
            (!seen.output || !same_bytes(seen.output, stream_.wire().data(), seen.bytes)))
            return "encoding";
        if (revision_of(document) != nodes_)
            return "revision";
        return check_tree(document, stream_);
    case operation::erase:
    case operation::replace: {
        if (seen.nodes != roots)
            return "root count";
        if (revision_of(document) != nodes_ + roots)
            return "revision";
        // Erasing leaves no node. Replacing leaves one leaf per root.
        const auto &expected = leaf(stream_);
        size_t visited = 0;
        std::string failure;
        const auto result =
            preorder(document, [&](tlv_kind_t kind, const tlv_element_t &element, size_t depth) {
                ++visited;
                if (kind != TLV_KIND_PRIMITIVE || depth != 0 ||
                    element.value.size != expected.value.size ||
                    !same_bytes(element.value.data, expected.value.data,
                                static_cast<size_t>(element.value.size))) {
                    failure = "replacement";
                }
            });
        if (result != TLV_OK)
            return "navigation";
        if (visited != (entry_.op == operation::erase ? 0 : roots))
            return "remaining nodes";
        return failure;
    }
    }
    return "operation";
}

runner::runner(const fixture &data, const tlv_allocator_t *allocator)
    : data_(data), options_(options_for(data.stream(), allocator)), leaf_(leaf(data.stream())),
      output_(data.stream().wire().size()), frames_(data.stream().frames())
{
    // Prepare the lookup lists here, so that reset() and run() never allocate.
    parents_.reserve(data.nodes() + 1);
    const auto &events = data.stream().events();
    const auto container = std::find_if(events.begin(), events.end(), [](const tlv_event_t &event) {
        return event.kind == TLV_EVENT_BEGIN;
    });
    if (container != events.end()) {
        probes_.push_back(container->element.tag);
    }
    probes_.push_back(leaf_.tag);
}

runner::~runner()
{
    destroy();
}

void runner::destroy()
{
    tlv_document_destroy(document_);
    document_ = nullptr;
}

tlv_result_t runner::build(observation *seen)
{
    size_t inserted = 0;
    const auto result = build_tree(document_, data_.stream(), &inserted);
    if (seen) {
        seen->result = result;
        seen->nodes = inserted;
    }
    return result;
}

tlv_result_t runner::reset()
{
    const auto op = data_.entry().op;
    // Reads keep their built document. Build starts from a new empty
    // document, and erase and replace from a newly built one.
    if (document_ && (op == operation::walk || op == operation::find || op == operation::encode)) {
        return TLV_OK;
    }
    destroy();
    tlv_result_t result = tlv_document_create(&options_, &document_);
    if (result != TLV_OK || op == operation::build) {
        return result;
    }
    if ((result = build(nullptr)) != TLV_OK || op != operation::find) {
        return result;
    }
    // Lookups search the roots and the children of every container. Each
    // stream has at most one container per level.
    parents_.assign(1, nullptr);
    const tlv_node_t *node = nullptr;
    result = tlv_document_first_child(document_, nullptr, &node);
    while (result == TLV_OK && node) {
        tlv_kind_t kind;
        if ((result = tlv_document_kind(document_, node, &kind)) != TLV_OK) {
            break;
        }
        if (kind == TLV_KIND_CONSTRUCTED) {
            parents_.push_back(node);
            result = tlv_document_first_child(document_, node, &node);
        } else {
            result = tlv_document_next_sibling(document_, node, &node);
        }
    }
    return result;
}

observation runner::run()
{
    observation seen;
    seen.nodes = 0;
    seen.bytes = 0;
    const auto header =
        data_.stream().format().identifier.size + data_.stream().format().length.size;
    switch (data_.entry().op) {
    case operation::build:
        build(&seen);
        break;
    case operation::walk:
        seen.result = preorder(document_, [&](tlv_kind_t, const tlv_element_t &element, size_t) {
            ++seen.nodes;
            seen.bytes += header + static_cast<size_t>(element.value.size);
        });
        break;
    case operation::find:
        seen.result = TLV_OK;
        for (const auto *parent : parents_) {
            // Find every child with each tag, visiting duplicates in order.
            for (const auto &probe : probes_) {
                const tlv_node_t *match = nullptr;
                do {
                    seen.result = tlv_document_find_child(document_, parent, match, &probe, &match);
                    seen.nodes += match ? 1 : 0;
                } while (seen.result == TLV_OK && match);
                if (seen.result != TLV_OK) {
                    return seen;
                }
            }
        }
        break;
    case operation::encode:
        // The workspace holds max_depth frames, so the encoding takes one pass.
        seen.result =
            tlv_document_encode(document_, nullptr, &data_.stream().format(), output_.data(),
                                output_.size(), frames_.data(), frames_.size(), &seen.bytes);
        seen.nodes = data_.nodes();
        seen.output = output_.data();
        break;
    case operation::erase:
    case operation::replace: {
        const tlv_node_t *node = nullptr;
        seen.result = tlv_document_first_child(document_, nullptr, &node);
        while (seen.result == TLV_OK && node) {
            // A replaced node's handle becomes invalid, so read its sibling first.
            const tlv_node_t *next = nullptr;
            if ((seen.result = tlv_document_next_sibling(document_, node, &next)) != TLV_OK) {
                break;
            }
            seen.result = data_.entry().op == operation::erase
                              ? tlv_document_erase(document_, node)
                              : tlv_document_replace(document_, node, &leaf_, nullptr);
            ++seen.nodes;
            node = next;
        }
        break;
    }
    }
    return seen;
}

} // namespace opentlv_bench::document
