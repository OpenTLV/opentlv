#include "document_model.hpp"
#include "generator.hpp"

#include <opentlv/document/document.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

namespace {

using document_model::bytes;
using document_model::none;
using document_model::prediction;
using integration_test::generator;

// A caller's allocator that records every outstanding block, can fail any
// one request and checks that each release matches an allocation.
struct heap {
    struct block {
        size_t size;
        size_t request; // Zero-based request that returned the block.

        bool operator==(const block &other) const
        {
            return size == other.size && request == other.request;
        }
    };

    size_t requests = 0;       // Calls to allocate, including failed ones.
    size_t releases = 0;       // Calls to release.
    size_t fail_at = SIZE_MAX; // Zero-based request that returns null.
    size_t failures = 0;       // Requests that returned null.
    std::map<const void *, block> live;
    size_t epoch = 0;          // First request of the call being checked.
    size_t older_releases = 0; // Releases of blocks allocated before epoch.

    static void *allocate(void *context, size_t size) noexcept
    {
        auto &self = *static_cast<heap *>(context);
        EXPECT_NE(0U, size);
        const size_t request = self.requests++;
        if (request == self.fail_at) {
            ++self.failures;
            return nullptr;
        }
        void *memory = std::malloc(size);
        EXPECT_NE(nullptr, memory);
        if (memory) {
            self.live.emplace(memory, block{size, request});
        }
        return memory;
    }

    static void release(void *context, void *memory, size_t size) noexcept
    {
        auto &self = *static_cast<heap *>(context);
        ++self.releases;
        const auto found = self.live.find(memory);
        if (found == self.live.end()) {
            ADD_FAILURE() << "released a block that is not outstanding: " << memory;
            return;
        }
        EXPECT_EQ(found->second.size, size) << "release size of " << memory;
        if (found->second.request < self.epoch) {
            ++self.older_releases;
        }
        self.live.erase(found);
        std::free(memory);
    }

    // Start checking a call. kept() is then true while every block that was
    // outstanding at the mark is still outstanding and nothing else is,
    // without copying the outstanding blocks.
    size_t mark()
    {
        epoch = requests;
        older_releases = 0;
        return live.size();
    }

    bool kept(size_t marked) const { return older_releases == 0 && live.size() == marked; }
};

// Outputs that a failed call must leave unchanged. They are never dereferenced.
const opentlv_document_node_t *marker()
{
    static int storage;
    return reinterpret_cast<const opentlv_document_node_t *>(&storage);
}

opentlv_document_t *marker_document()
{
    static int storage;
    return reinterpret_cast<opentlv_document_t *>(&storage);
}

bytes copy(const uint8_t *data, size_t size)
{
    return data ? bytes(data, data + size) : bytes{};
}

struct limits {
    size_t depth = SIZE_MAX;
    size_t nodes = SIZE_MAX;
    size_t size = SIZE_MAX;
};

// A document edited through the public functions beside the model that
// predicts it. handles and views are indexed by model id.
struct subject {
    subject(const opentlv_fixed_format_t &format, const limits &limit)
        : model(format, limit.depth, limit.nodes, limit.size)
    {
        const opentlv_document_options_t options{format,
                                                 {document_model::classify, &classified},
                                                 &allocator,
                                                 limit.depth,
                                                 limit.nodes,
                                                 limit.size,
                                                 0};
        // A failed creation leaves no block and preserves the output.
        storage.fail_at = 0;
        opentlv_document_t *failed = marker_document();
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION, opentlv_document_create(&options, &failed));
        EXPECT_EQ(marker_document(), failed);
        EXPECT_TRUE(storage.live.empty());
        storage.fail_at = SIZE_MAX;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));
        own_storage = storage.live;
        EXPECT_FALSE(own_storage.empty());
        EXPECT_EQ(0U, classified);
        // Tags that the lookups probe. Each one-byte tag also has a duplicate
        // in wider formats, which differs only in its last byte.
        for (const uint8_t first : bytes{0x01, 0x02, 0x20, 0x21}) {
            for (const uint8_t last : bytes{0x00, 0x01}) {
                bytes tag(format.identifier.size, 0x00);
                tag[0] = first;
                tag.back() = static_cast<uint8_t>(tag.size() > 1 ? last : first);
                if (tag.size() > 1 || last == 0) {
                    tags.push_back(tag);
                }
            }
        }
    }

    ~subject()
    {
        opentlv_document_destroy(document);
        EXPECT_TRUE(storage.live.empty());
        EXPECT_EQ(storage.requests - storage.failures, storage.releases);
    }

    subject(const subject &) = delete;
    subject &operator=(const subject &) = delete;

    const opentlv_document_node_t *handle(size_t id) const
    {
        return id == none ? nullptr : handles[id];
    }

    // Record the handle of a node that the model has just added, with the
    // views that must stay unchanged until the node is invalidated.
    void adopt(size_t id, const opentlv_document_node_t *node)
    {
        handles.resize(model.count(), nullptr);
        views.resize(model.count(), opentlv_element_t{});
        handles[id] = node;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node, &views[id]));
    }

    // Forget the handles that an erasure or replacement invalidates.
    void invalidate(const std::vector<size_t> &ids)
    {
        for (const size_t id : ids) {
            handles[id] = nullptr;
        }
    }

    heap storage;
    opentlv_allocator_t allocator{heap::allocate, heap::release, &storage};
    size_t classified = 0;
    document_model::model model;
    opentlv_document_t *document = nullptr;
    std::map<const void *, heap::block> own_storage; // Blocks of an empty document.
    std::vector<bytes> tags;
    std::vector<const opentlv_document_node_t *> handles;
    std::vector<opentlv_element_t> views;
    bool thorough = true; // Compare the whole tree after every failed attempt.
};

using step_fn = opentlv_result_t (*)(const opentlv_document_t *, const opentlv_document_node_t *,
                                     const opentlv_document_node_t **);

// One navigation step, or null after a failure, which the expectation reports.
const opentlv_document_node_t *step(step_fn fn, const opentlv_document_t *document,
                                    const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *result = nullptr;
    EXPECT_EQ(OPENTLV_OK, fn(document, node, &result));
    return result;
}

// Walk one sibling sequence in the given direction, stopping after one more
// node than expected so that a cycle cannot hang the test.
std::vector<const opentlv_document_node_t *> walk(const subject &s,
                                                  const opentlv_document_node_t *parent,
                                                  step_fn start, step_fn advance, size_t expected)
{
    std::vector<const opentlv_document_node_t *> found;
    for (auto node = step(start, s.document, parent); node && found.size() <= expected;
         node = step(advance, s.document, node)) {
        found.push_back(node);
    }
    return found;
}

// Compare the document with the model through the public reads alone: the
// revision, every sibling sequence in both directions, parents, kinds, the
// owned bytes and their unchanged view addresses, and every lookup of the
// probe tags, including duplicates. The reads must not allocate, release,
// classify or change the revision.
void expect_same_tree(const subject &s)
{
    const auto requests = s.storage.requests;
    const auto releases = s.storage.releases;
    const auto classified = s.classified;
    uint64_t revision = UINT64_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(s.document, &revision));
    EXPECT_EQ(s.model.revision(), revision);

    std::vector<size_t> parents{none};
    const auto ids = s.model.live_ids();
    parents.insert(parents.end(), ids.begin(), ids.end());
    std::set<const opentlv_document_node_t *> distinct;
    size_t visited = 0;
    for (const size_t parent : parents) {
        const auto parent_handle = s.handle(parent);
        const auto &children = s.model.children(parent);
        std::vector<const opentlv_document_node_t *> expected;
        for (const size_t child : children) {
            expected.push_back(s.handle(child));
        }
        EXPECT_EQ(expected, walk(s, parent_handle, opentlv_document_first_child,
                                 opentlv_document_next_sibling, expected.size()));
        const std::vector<const opentlv_document_node_t *> reversed(expected.rbegin(),
                                                                    expected.rend());
        EXPECT_EQ(reversed, walk(s, parent_handle, opentlv_document_last_child,
                                 opentlv_document_prev_sibling, expected.size()));
        for (const size_t child : children) {
            const auto node = s.handle(child);
            const auto &state = s.model.at(child);
            distinct.insert(node);
            ++visited;
            EXPECT_EQ(parent_handle, step(opentlv_document_parent, s.document, node));
            opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
            EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(s.document, node, &kind));
            EXPECT_EQ(state.kind, kind);
            opentlv_element_t view{};
            EXPECT_EQ(OPENTLV_OK, opentlv_document_element(s.document, node, &view));
            const auto &recorded = s.views[child];
            EXPECT_EQ(recorded.tag.data, view.tag.data);
            EXPECT_EQ(recorded.value.data, view.value.data);
            EXPECT_EQ(state.tag, copy(view.tag.data, view.tag.size));
            EXPECT_EQ(state.payload, copy(view.value.data, static_cast<size_t>(view.value.size)));
            if (state.kind == OPENTLV_KIND_CONSTRUCTED) {
                EXPECT_EQ(nullptr, view.value.data);
                EXPECT_EQ(0U, view.value.size);
            }
        }
        for (const auto &probe : s.tags) {
            // The children with the probe's tag, in order, then the end.
            std::vector<const opentlv_document_node_t *> matches;
            for (const size_t child : children) {
                if (s.model.at(child).tag == probe) {
                    matches.push_back(s.handle(child));
                }
            }
            matches.push_back(nullptr);
            // Repeat the lookup after each match. Only a valid handle that
            // the model expects is passed back as after.
            const opentlv_tag_t tag{probe.data(), probe.size()};
            const opentlv_document_node_t *after = nullptr;
            for (const auto wanted : matches) {
                const opentlv_document_node_t *match = marker();
                EXPECT_EQ(OPENTLV_OK, opentlv_document_find_child(s.document, parent_handle, after,
                                                                  &tag, &match));
                EXPECT_EQ(wanted, match);
                if (!wanted || match != wanted) {
                    break;
                }
                after = match;
            }
        }
    }
    // Every live node appears once, and valid handles are equal only to themselves.
    EXPECT_EQ(s.model.live_nodes(), visited);
    EXPECT_EQ(s.model.live_nodes(), distinct.size());
    EXPECT_EQ(requests, s.storage.requests);
    EXPECT_EQ(releases, s.storage.releases);
    EXPECT_EQ(classified, s.classified);
}

// A rejected edit returns the predicted result, keeps the output, classifies
// only when the failure follows classification, and changes nothing.
template<class Call> void expect_rejected(subject &s, const prediction &expected, Call call)
{
    const auto blocks = s.storage.mark();
    const auto classified = s.classified;
    const opentlv_document_node_t *output = marker();
    EXPECT_EQ(expected.result, call(&output));
    EXPECT_EQ(marker(), output);
    EXPECT_EQ(classified + (expected.classified ? 1 : 0), s.classified);
    EXPECT_TRUE(s.storage.kept(blocks));
    expect_same_tree(s);
}

// Run an edit that the model accepts, first failing its first allocation
// request, then its second, and so on, until it makes no request that fails
// and completes. Each failed attempt must return OPENTLV_ERR_ALLOCATION and
// leave the document, its blocks and the output as they were.
//
// Each failed attempt must reach the request that fails, so an edit that
// makes N requests completes at attempt N, having failed each request once.
// The completed edit must make exactly that many requests.
template<class Call> const opentlv_document_node_t *expect_completed(subject &s, Call call)
{
    for (size_t point = 0;; ++point) {
        const auto blocks = s.storage.mark();
        const auto classified = s.classified;
        const auto failures = s.storage.failures;
        const auto requests = s.storage.requests;
        s.storage.fail_at = requests + point;
        const opentlv_document_node_t *output = marker();
        const auto result = call(&output);
        s.storage.fail_at = SIZE_MAX;
        EXPECT_EQ(classified + 1, s.classified);
        if (result == OPENTLV_OK) {
            // A new node needs storage, so at least one request was made.
            EXPECT_NE(0U, point);
            EXPECT_EQ(point, s.storage.requests - requests);
            EXPECT_NE(marker(), output);
            EXPECT_NE(nullptr, output);
            return output;
        }
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION, result);
        EXPECT_EQ(failures + 1, s.storage.failures);
        EXPECT_EQ(marker(), output);
        EXPECT_TRUE(s.storage.kept(blocks));
        if (s.thorough) {
            expect_same_tree(s);
        } else {
            uint64_t revision = UINT64_MAX;
            EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(s.document, &revision));
            EXPECT_EQ(s.model.revision(), revision);
        }
        if (::testing::Test::HasFailure()) {
            return nullptr;
        }
    }
}

// Insert element into parent before before, as the model predicts. Store the
// new node's id in *id when the insertion succeeds.
opentlv_result_t insert(subject &s, size_t parent, size_t before, const opentlv_element_t &element,
                        size_t *id = nullptr)
{
    const auto expected = s.model.insert_result(parent, before, element);
    const auto call = [&](const opentlv_document_node_t **output) {
        return opentlv_document_insert(s.document, s.handle(parent), s.handle(before), &element,
                                       output);
    };
    if (expected.result != OPENTLV_OK) {
        expect_rejected(s, expected, call);
        return expected.result;
    }
    const auto tag = copy(element.tag.data, element.tag.size);
    const auto payload = copy(element.value.data, static_cast<size_t>(element.value.size));
    const auto node = expect_completed(s, call);
    if (!node) {
        return OPENTLV_ERR_ALLOCATION;
    }
    const size_t created = s.model.insert(parent, before, tag, payload);
    s.adopt(created, node);
    if (id) {
        *id = created;
    }
    return OPENTLV_OK;
}

opentlv_result_t insert(subject &s, size_t parent, size_t before, const bytes &tag,
                        const bytes &payload = {}, size_t *id = nullptr)
{
    const opentlv_element_t element{{tag.data(), tag.size()},
                                    {payload.empty() ? nullptr : payload.data(), payload.size()}};
    return insert(s, parent, before, element, id);
}

// Replace target with element, which may borrow target's own bytes.
opentlv_result_t replace(subject &s, size_t target, const opentlv_element_t &element,
                         size_t *id = nullptr)
{
    const auto expected = s.model.replace_result(target, element);
    const auto call = [&](const opentlv_document_node_t **output) {
        return opentlv_document_replace(s.document, s.handle(target), &element, output);
    };
    if (expected.result != OPENTLV_OK) {
        expect_rejected(s, expected, call);
        return expected.result;
    }
    // Copy before the call: the replacement releases borrowed bytes.
    const auto tag = copy(element.tag.data, element.tag.size);
    const auto payload = copy(element.value.data, static_cast<size_t>(element.value.size));
    const auto removed = s.model.subtree(target);
    const auto node = expect_completed(s, call);
    if (!node) {
        return OPENTLV_ERR_ALLOCATION;
    }
    const size_t created = s.model.replace(target, tag, payload);
    s.invalidate(removed);
    s.adopt(created, node);
    if (id) {
        *id = created;
    }
    return OPENTLV_OK;
}

// Erase target. Erasing releases storage without allocating or classifying.
void erase(subject &s, size_t target)
{
    const auto requests = s.storage.requests;
    const auto classified = s.classified;
    const auto blocks = s.storage.live.size();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_erase(s.document, s.handle(target)));
    EXPECT_EQ(requests, s.storage.requests);
    EXPECT_EQ(classified, s.classified);
    EXPECT_LT(s.storage.live.size(), blocks);
    const auto removed = s.model.subtree(target);
    s.model.erase(target);
    s.invalidate(removed);
}

// An element for a random edit. It owns its bytes or borrows the view of a
// live node, and is sometimes malformed.
struct element_case {
    bytes tag, payload;
    opentlv_element_t view{};
};

// Bytes that a new primitive under parent can add before reaching the
// outermost ancestor's length field or the size limit, as if replaced had
// already been removed.
uint64_t room(const subject &s, size_t parent, size_t replaced)
{
    const auto &m = s.model;
    const uint64_t removed = replaced == none ? 0 : m.encoded_size(replaced);
    uint64_t available = m.max_size() - (m.encoded_size() - removed);
    if (parent != none) {
        const uint64_t value = m.encoded_size(m.outermost(parent)) - m.header();
        available = std::min(available, m.length_limit() - (value - removed));
    }
    return available;
}

// parent is where the element goes, and replaced the node it replaces, if any.
void make_element(const subject &s, generator &g, size_t parent, size_t replaced, element_case &e)
{
    const auto ids = s.model.live_ids();
    if (replaced != none && g.chance(20)) {
        e.view = s.views[replaced]; // The replaced node's own bytes.
        return;
    }
    if (!ids.empty() && g.chance(15)) {
        e.view = s.views[ids[g.below(ids.size())]]; // Another node's bytes.
        return;
    }
    e.tag = s.tags[g.below(s.tags.size())];
    if (g.chance(6)) {
        const uint8_t misbehaving[] = {document_model::rejected, document_model::ends,
                                       document_model::unclassified};
        e.tag[0] = misbehaving[g.below(3)];
    }
    size_t size = 0;
    const size_t roll = g.below(100);
    if ((e.tag[0] & 0xF0) == 0x20 && roll < 85) {
        size = 0; // A constructed tag usually comes without a value.
    } else if (roll < 70) {
        size = g.below(7);
    } else if (roll < 92) {
        size = g.below(41);
    } else {
        size = 250 + g.below(51); // Around a one-byte length field's limit.
    }
    // Sometimes fill the remaining room exactly, or exceed it by one byte.
    const uint64_t available = room(s, parent, replaced);
    if ((e.tag[0] & 0xF0) != 0x20 && g.chance(20) && available >= s.model.header() &&
        available - s.model.header() < 600) {
        size = static_cast<size_t>(available - s.model.header()) + g.below(2);
    }
    for (size_t i = 0; i < size; ++i) {
        e.payload.push_back(static_cast<uint8_t>(g.next()));
    }
    const size_t width = e.tag.size();
    e.tag.push_back(0x00); // Room for a tag one byte too wide.
    e.view = {{e.tag.data(), width}, {size == 0 ? nullptr : e.payload.data(), size}};
    switch (g.below(50)) {
    case 0:
        e.view.tag.size = width + 1;
        break;
    case 1:
        e.view.tag.size = width - 1;
        e.view.tag.data = width == 1 ? nullptr : e.view.tag.data;
        break;
    case 2:
        e.view.tag.data = nullptr;
        break;
    case 3:
        e.view.value = {nullptr, size + 1};
        break;
    default:
        break;
    }
}

// A live node, or none for the root sequence.
size_t pick(const subject &s, generator &g, size_t none_percent)
{
    const auto ids = s.model.live_ids();
    return ids.empty() || g.chance(none_percent) ? none : ids[g.below(ids.size())];
}

opentlv_result_t random_insert(subject &s, generator &g)
{
    const size_t parent = pick(s, g, 30); // Sometimes primitive.
    size_t before = none;
    if (g.chance(50)) {
        const auto &siblings = s.model.children(parent);
        before = !siblings.empty() && g.chance(85) ? siblings[g.below(siblings.size())]
                                                   : pick(s, g, 0); // Sometimes misplaced.
    }
    element_case e;
    make_element(s, g, parent, none, e);
    return insert(s, parent, before, e.view);
}

opentlv_result_t random_replace(subject &s, generator &g)
{
    const size_t target = pick(s, g, 0);
    if (target == none) {
        return random_insert(s, g);
    }
    element_case e;
    make_element(s, g, s.model.at(target).parent, target, e);
    return replace(s, target, e.view);
}

// Lookups with an after outside parent, or a tag of the wrong width.
void random_lookup_error(const subject &s, generator &g)
{
    const size_t parent = pick(s, g, 30);
    const size_t after = pick(s, g, 0);
    const uint8_t tag_bytes[] = {0x01, 0x00, 0x00, 0x00};
    const size_t width = s.model.tag_width();
    const opentlv_tag_t tag{tag_bytes, g.chance(50) ? width : width + 1};
    size_t expected = none;
    const auto result = s.model.find_result(parent, after, tag, expected);
    const opentlv_document_node_t *match = marker();
    EXPECT_EQ(result, opentlv_document_find_child(s.document, s.handle(parent), s.handle(after),
                                                  &tag, &match));
    EXPECT_EQ(result == OPENTLV_OK ? s.handle(expected) : marker(), match);
}

// Calls that name a node of other return OPENTLV_ERR_INVALID_ARG before checking
// the element, and change neither document.
void foreign_calls(subject &s, const subject &other, generator &g)
{
    const size_t foreign_id = pick(other, g, 0);
    const auto foreign = other.handle(foreign_id);
    const auto blocks = s.storage.mark();
    const auto other_requests = other.storage.requests;
    const auto other_releases = other.storage.releases;
    const auto classified = s.classified;
    const auto other_classified = other.classified;
    element_case e;
    make_element(s, g, none, none, e);
    const opentlv_document_node_t *output = marker();
    const opentlv_document_t *document = s.document;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert(s.document, foreign, nullptr, &e.view, &output));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert(s.document, nullptr, foreign, &e.view, &output));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_replace(s.document, foreign, &e.view, &output));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_erase(s.document, foreign));
    for (const step_fn read :
         {opentlv_document_first_child, opentlv_document_last_child, opentlv_document_next_sibling,
          opentlv_document_prev_sibling, opentlv_document_parent}) {
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, read(document, foreign, &output));
    }
    const opentlv_tag_t tag{s.tags[0].data(), s.tags[0].size()};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_find_child(document, foreign, nullptr, &tag, &output));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_find_child(document, nullptr, foreign, &tag, &output));
    EXPECT_EQ(marker(), output);
    // Start from the kind that the foreign node does not have.
    const auto unchanged = other.model.at(foreign_id).kind == OPENTLV_KIND_PRIMITIVE
                               ? OPENTLV_KIND_CONSTRUCTED
                               : OPENTLV_KIND_PRIMITIVE;
    opentlv_kind_t kind = unchanged;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_kind(document, foreign, &kind));
    EXPECT_EQ(unchanged, kind);
    opentlv_element_t view{{tag.data, 1}, {tag.data, 1}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_element(document, foreign, &view));
    EXPECT_EQ(tag.data, view.tag.data);
    EXPECT_EQ(tag.data, view.value.data);
    EXPECT_EQ(classified, s.classified);
    EXPECT_EQ(other_classified, other.classified);
    EXPECT_TRUE(s.storage.kept(blocks));
    EXPECT_EQ(other_requests, other.storage.requests);
    EXPECT_EQ(other_releases, other.storage.releases);
    expect_same_tree(s);
    expect_same_tree(other);
}

// Erase every root and check that only the document's own storage remains.
void expect_emptied(subject &s)
{
    while (!s.model.children(none).empty()) {
        erase(s, s.model.children(none).front());
    }
    EXPECT_EQ(s.own_storage, s.storage.live);
    expect_same_tree(s);
}

// Formats with one-, two- and three-byte tags, length fields of one, two and
// four bytes, and both byte orders.
const opentlv_fixed_format_t formats[] = {
    {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{2}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
    {{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{3}, {1, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
};

// Run the 200 random calls of one seed. Count the result of each insertion
// and replacement in seen, and the injected allocation failures in injected.
void check_sequence(uint64_t seed, std::map<opentlv_result_t, size_t> &seen, size_t &injected)
{
    // Limits from zero to unlimited, so that each boundary is reached.
    const size_t depths[] = {0, 1, 2, 4, SIZE_MAX};
    const size_t node_limits[] = {0, 1, 8, 40, SIZE_MAX};
    const size_t sizes[] = {0, 16, 160, 900, SIZE_MAX};
    generator g(seed);
    const auto &format = formats[g.below(4)];
    const limits limit{depths[g.below(5)], node_limits[g.below(5)], sizes[g.below(5)]};
    subject s(format, limit);
    subject other(format, {});
    size_t container = none;
    ASSERT_EQ(OPENTLV_OK, insert(other, none, none, other.tags.back(), {}, &container));
    ASSERT_EQ(OPENTLV_OK, insert(other, container, none, other.tags.front(), {1}));
    ASSERT_EQ(OPENTLV_OK, insert(other, none, none, other.tags.front(), {}));
    for (size_t i = 0; i < 200 && !::testing::Test::HasFailure(); ++i) {
        const size_t roll = g.below(20);
        if (roll < 10) {
            ++seen[random_insert(s, g)];
        } else if (roll < 14) {
            ++seen[random_replace(s, g)];
        } else if (roll < 16) {
            const size_t target = pick(s, g, 0);
            if (target != none) {
                erase(s, target);
            }
        } else if (roll < 18) {
            random_lookup_error(s, g);
        } else {
            foreign_calls(s, other, g);
        }
        expect_same_tree(s);
    }
    expect_emptied(s);
    injected += s.storage.failures - 1; // Creation's failure is counted separately.
}

TEST(DocumentModel, MatchesRandomEditsWithAnAllocationFailureAtEveryRequest)
{
    std::map<opentlv_result_t, size_t> seen;
    size_t injected = 0;
    for (uint64_t seed = 1; seed <= 64 && !HasFailure(); ++seed) {
        check_sequence(seed, seen, injected);
        if (HasFailure()) {
            ADD_FAILURE() << "The failures above come from seed " << seed << '.';
        }
    }
    // The sequences reach every documented outcome of an edit.
    for (const auto result :
         {OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG, OPENTLV_ERR_INVALID_TAG_SIZE,
          OPENTLV_ERR_INVALID_LENGTH, OPENTLV_ERR_NESTING, OPENTLV_ERR_DEPTH, OPENTLV_ERR_LIMIT}) {
        EXPECT_NE(0U, seen[result]) << opentlv_result_string(result);
    }
    EXPECT_LT(500U, injected);
}

TEST(DocumentModel, MatchesAChainTwoThousandConstructedNodesDeep)
{
    constexpr size_t levels = 2000;
    // A two-byte length holds the outermost value of 3 * 2,000 header bytes.
    subject s({{1}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {levels, SIZE_MAX, SIZE_MAX});
    s.thorough = false;
    std::vector<size_t> chain;
    size_t parent = none;
    for (size_t i = 0; i < levels && !HasFailure(); ++i) {
        ASSERT_EQ(OPENTLV_OK, insert(s, parent, none, bytes{static_cast<uint8_t>(0x20 | (i & 1))},
                                     {}, &parent));
        chain.push_back(parent);
    }
    // The deepest constructed node is at depth 1,999. The depth limit applies
    // only to constructed nodes: a primitive node can be a child of any
    // constructed node (docs/document.md, Limits and checked arithmetic).
    EXPECT_EQ(OPENTLV_ERR_DEPTH, insert(s, parent, none, bytes{0x20}));
    for (uint8_t i = 0; i < 8; ++i) {
        ASSERT_EQ(OPENTLV_OK, insert(s, parent, none, bytes{0x01}, {i}));
    }
    s.thorough = true;
    expect_same_tree(s);
    erase(s, chain[levels / 2]);
    expect_same_tree(s);
    // Replacing the outermost node releases the rest of the chain.
    const uint8_t payload[] = {0xAA};
    ASSERT_EQ(OPENTLV_OK, replace(s, chain.front(), {{payload, 1}, {payload, 1}}));
    expect_same_tree(s);
    expect_emptied(s);
}

TEST(DocumentModel, MatchesTwoThousandSiblingsWithDuplicateTags)
{
    constexpr size_t width = 2000;
    subject s({{1}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {});
    s.thorough = false;
    generator g(0x141);
    size_t root = none;
    ASSERT_EQ(OPENTLV_OK, insert(s, none, none, bytes{0x20}, {}, &root));
    for (size_t i = 0; i < width && !HasFailure(); ++i) {
        const auto &children = s.model.children(root);
        const size_t before =
            children.empty() || g.chance(50) ? none : children[g.below(children.size())];
        const bytes tag{static_cast<uint8_t>(0x01 + g.below(2))};
        ASSERT_EQ(OPENTLV_OK, insert(s, root, before, tag, {static_cast<uint8_t>(i)}));
    }
    s.thorough = true;
    expect_same_tree(s);
    s.thorough = false;
    const auto children = s.model.children(root);
    for (size_t i = 0; i < children.size(); ++i) {
        if (i % 3 == 0) {
            erase(s, children[i]);
        } else if (i % 5 == 0) {
            ASSERT_EQ(OPENTLV_OK,
                      replace(s, children[i], {{s.tags.back().data(), 1}, {nullptr, 0}}));
        }
    }
    s.thorough = true;
    expect_same_tree(s);
    expect_emptied(s);
}

} // namespace
