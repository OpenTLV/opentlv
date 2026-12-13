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
    case operation::measure:
        return "measure";
    case operation::encode_selected:
        return "encode-selected";
    case operation::erase:
        return "erase";
    case operation::replace:
        return "replace";
    case operation::parse:
        return "parse";
    case operation::parse_located:
        return "parse-located";
    case operation::builder:
        return "builder";
    case operation::subtree:
        return "subtree";
    }
    return "unknown";
}

// Operations that create the document's nodes from the stream's wire bytes or
// events, rather than by insertion.
bool imports(operation op)
{
    return op == operation::parse || op == operation::parse_located || op == operation::builder ||
           op == operation::subtree;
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
    return static_cast<size_t>(std::count_if(
        stream.events().begin(), stream.events().end(),
        [](const opentlv_event_t &event) { return event.kind != OPENTLV_EVENT_KIND_END; }));
}

size_t count_roots(const tree::fixture &stream)
{
    return static_cast<size_t>(std::count_if(
        stream.events().begin(), stream.events().end(), [](const opentlv_event_t &event) {
            return event.kind != OPENTLV_EVENT_KIND_END && event.depth == 0;
        }));
}

// The first primitive element of the stream, which replace inserts.
opentlv_element_t leaf(const tree::fixture &stream)
{
    const auto found = std::find_if(
        stream.events().begin(), stream.events().end(),
        [](const opentlv_event_t &event) { return event.kind == OPENTLV_EVENT_KIND_ELEMENT; });
    return found == stream.events().end() ? opentlv_element_t{} : found->element;
}

// The stream's tree fits the limits exactly: its nesting, its nodes and its
// encoded size. Only parse_located records source locations.
opentlv_document_options_t options_for(const workload &entry, const tree::fixture &stream,
                                       const opentlv_allocator_t *allocator)
{
    const uint32_t flags = entry.op == operation::parse_located
                               ? static_cast<uint32_t>(OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS)
                               : 0;
    return {stream.format(),     {tree::classify, nullptr}, allocator, stream.frames(),
            count_nodes(stream), stream.wire().size(),      flags};
}

// Insert the stream's elements in document order. A container takes the
// place of the parent until its END event, which climbs back with
// opentlv_document_parent, so building needs no storage of its own.
opentlv_result_t build_tree(opentlv_document_t *document, const tree::fixture &stream,
                            size_t *inserted)
{
    const opentlv_document_node_t *parent = nullptr;
    size_t count = 0;
    for (const auto &event : stream.events()) {
        opentlv_result_t result;
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            result = opentlv_document_parent(document, parent, &parent);
        } else if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            const opentlv_element_t element{event.element.tag, {nullptr, 0}};
            result = opentlv_document_insert(document, parent, nullptr, &element, &parent);
            ++count;
        } else {
            result = opentlv_document_insert(document, parent, nullptr, &event.element, nullptr);
            ++count;
        }
        if (result != OPENTLV_OK) {
            return result;
        }
    }
    *inserted = count;
    return OPENTLV_OK;
}

// Visit every node in document order with its handle, kind, element and
// depth, using only navigation, without recursion or storage.
template<class Visit> opentlv_result_t preorder(const opentlv_document_t *document, Visit visit)
{
    const opentlv_document_node_t *node = nullptr;
    size_t depth = 0;
    opentlv_result_t result = opentlv_document_first_child(document, nullptr, &node);
    while (result == OPENTLV_OK && node) {
        opentlv_kind_t kind;
        opentlv_element_t element;
        if ((result = opentlv_document_kind(document, node, &kind)) != OPENTLV_OK ||
            (result = opentlv_document_element(document, node, &element)) != OPENTLV_OK) {
            break;
        }
        visit(node, kind, element, depth);
        const opentlv_document_node_t *next = nullptr;
        if (kind == OPENTLV_KIND_CONSTRUCTED &&
            (result = opentlv_document_first_child(document, node, &next)) != OPENTLV_OK) {
            break;
        }
        if (next) {
            ++depth;
            node = next;
            continue;
        }
        while (node &&
               (result = opentlv_document_next_sibling(document, node, &next)) == OPENTLV_OK &&
               !next) {
            if ((result = opentlv_document_parent(document, node, &node)) != OPENTLV_OK) {
                break;
            }
            depth -= node ? 1 : 0;
        }
        node = next;
    }
    return result;
}

std::vector<opentlv_event_t> expected_nodes(const tree::fixture &stream)
{
    std::vector<opentlv_event_t> expected;
    for (const auto &event : stream.events()) {
        if (event.kind != OPENTLV_EVENT_KIND_END) {
            expected.push_back(event);
        }
    }
    return expected;
}

// Compare the document's nodes with the expected preorder, including owned bytes.
std::string check_tree(const opentlv_document_t *document,
                       const std::vector<opentlv_event_t> &expected)
{
    size_t index = 0;
    std::string failure;
    const auto result = preorder(document, [&](const opentlv_document_node_t *, opentlv_kind_t kind,
                                               const opentlv_element_t &element, size_t depth) {
        if (!failure.empty()) {
            return;
        }
        if (index == expected.size()) {
            failure = "extra node";
            return;
        }
        const auto &event = expected[index++];
        const bool constructed = event.kind == OPENTLV_EVENT_KIND_BEGIN;
        const size_t payload = constructed ? 0 : static_cast<size_t>(event.element.value.size);
        if (kind != (constructed ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE) ||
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
    if (result != OPENTLV_OK) {
        return "navigation";
    }
    if (failure.empty() && index != expected.size()) {
        return "missing node";
    }
    return failure;
}

// Compare each node's source location with the extent of the stream's BEGIN
// or ELEMENT event: its offset, and its header and declared value size. A
// document without locations must report none.
std::string check_locations(const opentlv_document_t *document, const tree::fixture &stream,
                            bool located)
{
    std::vector<opentlv_document_source_location_t> expected;
    const size_t header = stream.format().identifier.size + stream.format().length.size;
    for (const auto &event : stream.events()) {
        if (event.kind != OPENTLV_EVENT_KIND_END) {
            expected.push_back(
                located ? opentlv_document_source_location_t{event.offset,
                                                             header + static_cast<size_t>(
                                                                          event.element.value.size)}
                        : opentlv_document_source_location_t{0, 0});
        }
    }
    size_t index = 0;
    std::string failure;
    const auto result = preorder(document, [&](const opentlv_document_node_t *node, opentlv_kind_t,
                                               const opentlv_element_t &, size_t) {
        opentlv_document_source_location_t location{SIZE_MAX, SIZE_MAX};
        if (!failure.empty()) {
            return;
        }
        if (index == expected.size() ||
            opentlv_document_source_location(document, node, &location) != OPENTLV_OK) {
            failure = "source location";
            return;
        }
        const auto &want = expected[index++];
        if (location.offset != want.offset || location.size != want.size) {
            failure = "source location";
        }
    });
    if (result != OPENTLV_OK) {
        return "navigation";
    }
    return failure;
}

uint64_t revision_of(const opentlv_document_t *document)
{
    uint64_t revision = UINT64_MAX;
    return opentlv_document_revision(document, &revision) == OPENTLV_OK ? revision : UINT64_MAX;
}

} // namespace

std::string workload::id() const
{
    return std::string("v1/") + operation_name(op) + "/" + shape_name(form) + std::to_string(count);
}

bool read_only(operation op)
{
    return op == operation::walk || op == operation::find || op == operation::measure ||
           op == operation::encode || op == operation::encode_selected;
}

std::vector<workload> workloads()
{
    std::vector<workload> cases;
    for (const auto op :
         {operation::build, operation::walk, operation::find, operation::encode, operation::erase,
          operation::replace, operation::parse, operation::parse_located, operation::builder,
          operation::subtree, operation::measure}) {
        cases.push_back({op, tree::shape::flat, 64});
        cases.push_back({op, tree::shape::wide, 64});
        for (size_t depth : {1u, 4u, 16u, 64u}) {
            cases.push_back({op, tree::shape::chain, depth});
        }
    }
    for (const auto op : {operation::parse, operation::measure, operation::encode}) {
        cases.push_back({op, tree::shape::flat, 0});
    }
    // Select the first child of the outer container in each nested stream.
    cases.push_back({operation::encode_selected, tree::shape::wide, 64});
    cases.push_back({operation::encode_selected, tree::shape::chain, 4});
    cases.push_back({operation::encode_selected, tree::shape::chain, 64});
    return cases;
}

void *counter::allocate(void *context, size_t size) noexcept
{
    auto &self = *static_cast<counter *>(context);
    if (++self.requests == self.fail_request) {
        return nullptr;
    }
    void *block = std::malloc(size);
    if (block) {
        ++self.blocks;
        self.bytes += size;
        self.peak_bytes = std::max(self.peak_bytes, self.bytes);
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
    // Measure the storage of the empty and the built document. An import
    // builds the document its own way, with its own options.
    counter storage;
    const auto allocator = storage.allocator();
    const auto options = options_for(entry, stream_, &allocator);
    opentlv_document_t *document = nullptr;
    size_t inserted = 0;
    if (opentlv_document_create(&options, &document) != OPENTLV_OK) {
        failure_ = "document creation";
        return;
    }
    empty_bytes_ = storage.bytes;
    if (imports(entry.op)) {
        opentlv_document_destroy(document);
        runner importer(*this, &allocator);
        const auto seen = importer.reset() == OPENTLV_OK ? importer.run() : observation{};
        if (seen.result != OPENTLV_OK || seen.nodes != nodes_) {
            failure_ = "import";
        } else {
            failure_ = check_tree(importer.document(), expected_nodes(stream_));
        }
        document_bytes_ = storage.bytes;
        document_blocks_ = storage.blocks;
        importer.destroy();
    } else {
        if (build_tree(document, stream_, &inserted) != OPENTLV_OK || inserted != nodes_) {
            failure_ = "build";
        } else {
            failure_ = check_tree(document, expected_nodes(stream_));
        }
        document_bytes_ = storage.bytes;
        document_blocks_ = storage.blocks;
        opentlv_document_destroy(document);
    }
    if (failure_.empty() && (storage.blocks != 0 || storage.bytes != 0)) {
        failure_ = "outstanding storage after destruction";
    }
}

size_t fixture::processed() const
{
    if (entry_.op == operation::encode_selected) {
        return entry_.form == tree::shape::wide ? 1 : nodes_ - 1;
    }
    return nodes_;
}

std::string fixture::validate(const opentlv_document_t *document, const observation &seen) const
{
    if (!failure_.empty())
        return failure_;
    if (!document)
        return "no document";
    if (seen.result != OPENTLV_OK)
        return "result";
    const size_t roots = count_roots(stream_);
    switch (entry_.op) {
    case operation::encode_selected: {
        const auto &child = stream_.events().at(1);
        const size_t size = stream_.format().identifier.size + stream_.format().length.size +
                            static_cast<size_t>(child.element.value.size);
        if (seen.nodes != processed() || seen.bytes != size || !seen.output ||
            !same_bytes(seen.output, stream_.wire().data() + child.offset, size))
            return "selected encoding";
        if (revision_of(document) != nodes_)
            return "revision";
        return check_tree(document, expected_nodes(stream_));
    }
    case operation::build:
    case operation::walk:
    case operation::find:
    case operation::measure:
    case operation::encode:
        if (seen.nodes != nodes_)
            return "node count";
        if ((entry_.op == operation::walk || entry_.op == operation::measure ||
             entry_.op == operation::encode) &&
            seen.bytes != stream_.wire().size())
            return "encoded bytes";
        if (entry_.op == operation::encode &&
            ((seen.bytes && !seen.output) ||
             !same_bytes(seen.output, stream_.wire().data(), seen.bytes)))
            return "encoding";
        if (revision_of(document) != nodes_)
            return "revision";
        return check_tree(document, expected_nodes(stream_));
    case operation::parse:
    case operation::parse_located:
    case operation::builder:
    case operation::subtree: {
        if (seen.nodes != nodes_)
            return "node count";
        // A subtree insertion is one edit per root. The other imports
        // publish a document at revision 0.
        if (revision_of(document) != (entry_.op == operation::subtree ? roots : 0))
            return "revision";
        const auto failure =
            check_locations(document, stream_, entry_.op == operation::parse_located);
        return failure.empty() ? check_tree(document, expected_nodes(stream_)) : failure;
    }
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
            preorder(document, [&](const opentlv_document_node_t *, opentlv_kind_t kind,
                                   const opentlv_element_t &element, size_t depth) {
                ++visited;
                if (kind != OPENTLV_KIND_PRIMITIVE || depth != 0 ||
                    element.value.size != expected.value.size ||
                    !same_bytes(element.value.data, expected.value.data,
                                static_cast<size_t>(element.value.size))) {
                    failure = "replacement";
                }
            });
        if (result != OPENTLV_OK)
            return "navigation";
        if (visited != (entry_.op == operation::erase ? 0 : roots))
            return "remaining nodes";
        return failure;
    }
    }
    return "operation";
}

std::string fixture::validate_failed_edit(const opentlv_document_t *document) const
{
    // Each insert or replace in these fixtures allocates. The final request
    // therefore belongs to the last edit, after all preceding edits committed.
    auto expected = expected_nodes(stream_);
    if (!document || expected.empty())
        return "missing document or edit fixture";

    uint64_t revision;
    if (entry_.op == operation::build) {
        expected.pop_back();
        revision = expected.size();
    } else {
        const size_t committed_roots = count_roots(stream_) - 1;
        const auto last_root =
            std::find_if(expected.rbegin(), expected.rend(),
                         [](const opentlv_event_t &event) { return event.depth == 0; });
        if (entry_.op == operation::subtree) {
            expected.erase(last_root.base() - 1, expected.end());
            revision = committed_roots;
        } else if (entry_.op == operation::replace) {
            // Earlier roots became primitive leaves. Preserve the final root
            // and all its descendants exactly as they were before replacement.
            expected.erase(expected.begin(), last_root.base() - 1);
            const opentlv_event_t replacement{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, leaf(stream_)};
            expected.insert(expected.begin(), committed_roots, replacement);
            revision = nodes_ + committed_roots;
        } else {
            return "unexpected allocating edit";
        }
    }
    if (revision_of(document) != revision)
        return "revision after failed edit";
    return check_tree(document, expected);
}

runner::runner(const fixture &data, const opentlv_allocator_t *allocator)
    : data_(data), options_(options_for(data.entry(), data.stream(), allocator)),
      leaf_(leaf(data.stream())), output_(data.stream().wire().size()),
      frames_(data.stream().frames())
{
    // Prepare the lookup lists and root spans here, so that reset() and
    // run() never allocate.
    parents_.reserve(data.nodes() + 1);
    const auto &events = data.stream().events();
    const size_t header =
        data.stream().format().identifier.size + data.stream().format().length.size;
    for (const auto &event : events) {
        if (event.kind != OPENTLV_EVENT_KIND_END && event.depth == 0) {
            roots_.emplace_back(event.offset,
                                header + static_cast<size_t>(event.element.value.size));
        }
    }
    const auto container =
        std::find_if(events.begin(), events.end(), [](const opentlv_event_t &event) {
            return event.kind == OPENTLV_EVENT_KIND_BEGIN;
        });
    if (container != events.end()) {
        probes_.push_back(container->element.tag);
    }
    if (leaf_.tag.size) {
        probes_.push_back(leaf_.tag);
    }
}

runner::~runner()
{
    destroy();
}

void runner::destroy()
{
    opentlv_document_destroy(document_);
    document_ = nullptr;
}

opentlv_result_t runner::build(observation *seen)
{
    size_t inserted = 0;
    const auto result = build_tree(document_, data_.stream(), &inserted);
    if (seen) {
        seen->result = result;
        seen->nodes = inserted;
    }
    return result;
}

opentlv_result_t runner::reset()
{
    const auto op = data_.entry().op;
    // Reads keep their built document. Build and subtree start from a new
    // empty document, erase and replace from a newly built one, and the other
    // imports from none.
    if (document_ && read_only(op)) {
        return OPENTLV_OK;
    }
    destroy();
    if (op == operation::parse || op == operation::parse_located || op == operation::builder) {
        return OPENTLV_OK;
    }
    opentlv_result_t result = opentlv_document_create(&options_, &document_);
    if (result != OPENTLV_OK || op == operation::build || op == operation::subtree) {
        return result;
    }
    result = build(nullptr);
    if (result == OPENTLV_OK && op == operation::encode_selected) {
        const opentlv_document_node_t *root = nullptr;
        result = opentlv_document_first_child(document_, nullptr, &root);
        if (result == OPENTLV_OK) {
            result = opentlv_document_first_child(document_, root, &selected_);
        }
    }
    if (result != OPENTLV_OK || op != operation::find) {
        return result;
    }
    // Lookups search the roots and the children of every container. Each
    // stream has at most one container per level.
    parents_.assign(1, nullptr);
    const opentlv_document_node_t *node = nullptr;
    result = opentlv_document_first_child(document_, nullptr, &node);
    while (result == OPENTLV_OK && node) {
        opentlv_kind_t kind;
        if ((result = opentlv_document_kind(document_, node, &kind)) != OPENTLV_OK) {
            break;
        }
        if (kind == OPENTLV_KIND_CONSTRUCTED) {
            parents_.push_back(node);
            result = opentlv_document_first_child(document_, node, &node);
        } else {
            result = opentlv_document_next_sibling(document_, node, &node);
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
        seen.result = preorder(document_, [&](const opentlv_document_node_t *, opentlv_kind_t,
                                              const opentlv_element_t &element, size_t) {
            ++seen.nodes;
            seen.bytes += header + static_cast<size_t>(element.value.size);
        });
        break;
    case operation::find:
        seen.result = OPENTLV_OK;
        for (const auto *parent : parents_) {
            // Find every child with each tag, visiting duplicates in order.
            for (const auto &probe : probes_) {
                const opentlv_document_node_t *match = nullptr;
                do {
                    seen.result =
                        opentlv_document_find_child(document_, parent, match, &probe, &match);
                    seen.nodes += match ? 1 : 0;
                } while (seen.result == OPENTLV_OK && match);
                if (seen.result != OPENTLV_OK) {
                    return seen;
                }
            }
        }
        break;
    case operation::measure:
        seen.result =
            opentlv_document_measure(document_, nullptr, &data_.stream().format(), &seen.bytes);
        seen.nodes = data_.nodes();
        break;
    case operation::encode_selected:
    case operation::encode:
        // The workspace holds max_depth frames, so the encoding takes one pass.
        seen.result =
            opentlv_document_encode(document_, selected_, &data_.stream().format(), output_.data(),
                                    output_.size(), frames_.data(), frames_.size(), &seen.bytes);
        seen.nodes = data_.processed();
        seen.output = output_.data();
        break;
    case operation::parse:
    case operation::parse_located: {
        const auto &wire = data_.stream().wire();
        seen.result = opentlv_document_parse(&options_, wire.data(), wire.size(), frames_.data(),
                                             frames_.size(), &document_);
        seen.nodes = seen.result == OPENTLV_OK ? data_.nodes() : 0;
        break;
    }
    case operation::builder: {
        // Create a builder, add every event, publish and destroy the builder.
        opentlv_document_builder_t *builder = nullptr;
        seen.result = opentlv_document_builder_create(&options_, &builder);
        for (const auto &event : data_.stream().events()) {
            if (seen.result != OPENTLV_OK) {
                break;
            }
            seen.result = opentlv_document_builder_add(builder, &event);
            seen.nodes += event.kind != OPENTLV_EVENT_KIND_END && seen.result == OPENTLV_OK ? 1 : 0;
        }
        if (seen.result == OPENTLV_OK) {
            seen.result = opentlv_document_builder_finish(builder, &document_);
        }
        opentlv_document_builder_destroy(builder);
        break;
    }
    case operation::subtree: {
        // Insert each root's exact span, as selected from the stream.
        const auto *wire = data_.stream().wire().data();
        seen.result = OPENTLV_OK;
        for (const auto &[offset, size] : roots_) {
            seen.result =
                opentlv_document_insert_subtree(document_, nullptr, nullptr, wire + offset, size,
                                                frames_.data(), frames_.size(), nullptr);
            if (seen.result != OPENTLV_OK) {
                break;
            }
        }
        seen.nodes = seen.result == OPENTLV_OK ? data_.nodes() : 0;
        break;
    }
    case operation::erase:
    case operation::replace: {
        const opentlv_document_node_t *node = nullptr;
        seen.result = opentlv_document_first_child(document_, nullptr, &node);
        while (seen.result == OPENTLV_OK && node) {
            // A replaced node's handle becomes invalid, so read its sibling first.
            const opentlv_document_node_t *next = nullptr;
            if ((seen.result = opentlv_document_next_sibling(document_, node, &next)) !=
                OPENTLV_OK) {
                break;
            }
            seen.result = data_.entry().op == operation::erase
                              ? opentlv_document_erase(document_, node)
                              : opentlv_document_replace(document_, node, &leaf_, nullptr);
            ++seen.nodes;
            node = next;
        }
        break;
    }
    }
    return seen;
}

} // namespace opentlv_bench::document
