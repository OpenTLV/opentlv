#include "accounting.hpp"
#include "fixture.h"
#include "heap.hpp"

#include <opentlv/document/document.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;
using nodes = std::vector<const opentlv_document_node_t *>;
using document_test::expect_accounting;
using document_test::heap;

// Tags 20 to 2F are constructed and F0 to F2 make the classifier misbehave.
// Every other tag is primitive.
constexpr uint8_t container = 0x20;
constexpr uint8_t rejected = 0xF0;     // The classifier returns an error.
constexpr uint8_t ends = 0xF1;         // The classifier returns OPENTLV_END.
constexpr uint8_t unclassified = 0xF2; // The classifier stores no kind.

opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    ++*static_cast<size_t *>(context);
    switch (tag->data[0]) {
    case rejected:
        return OPENTLV_ERR_NESTING;
    case ends:
        return OPENTLV_END;
    case unclassified:
        return OPENTLV_OK;
    default:
        *kind =
            (tag->data[0] & 0xF0) == container ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
        return OPENTLV_OK;
    }
}

constexpr opentlv_fixed_format_t one_byte = document_test::one_byte;
// One tag byte and a four-byte length, for values beyond 255 bytes.
constexpr opentlv_fixed_format_t wide{{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
// One tag byte and an eight-byte length, for sizes near SIZE_MAX.
constexpr opentlv_fixed_format_t widest{{1}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};

// A handle that a failed call must leave unchanged. It is never dereferenced.
const opentlv_document_node_t *unchanged_node()
{
    static int marker;
    return reinterpret_cast<const opentlv_document_node_t *>(&marker);
}

opentlv_element_t element_of(const bytes &tag, const bytes &payload = {})
{
    return {{tag.data(), tag.size()}, {payload.empty() ? nullptr : payload.data(), payload.size()}};
}

// An element that owns its bytes, for elements kept in a variable. Pass
// &view where the functions take an element.
struct owned {
    explicit owned(bytes tag_bytes, bytes payload_bytes = {})
        : tag(std::move(tag_bytes)), payload(std::move(payload_bytes)),
          view(element_of(tag, payload))
    {
    }

    owned(const owned &) = delete;
    owned &operator=(const owned &) = delete;

    const bytes tag, payload;
    const opentlv_element_t view;
};

bytes copy(const opentlv_value_t &value)
{
    return value.size == 0 ? bytes{} : bytes{value.data, value.data + value.size};
}

struct limits {
    size_t depth = SIZE_MAX;
    size_t nodes = SIZE_MAX;
    size_t size = SIZE_MAX;
};

// A document edited through the public functions. Its allocator checks every
// block when the test ends.
struct doc {
    explicit doc(const opentlv_fixed_format_t &format = one_byte, limits limit = {})
    {
        const opentlv_document_options_t options{
            format, {classify, &classified}, &allocator, limit.depth, limit.nodes, limit.size, 0};
        EXPECT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));
    }

    ~doc()
    {
        opentlv_document_destroy(document);
        EXPECT_TRUE(storage.live.empty());
        EXPECT_EQ(storage.requests - storage.failures, storage.releases);
    }

    doc(const doc &) = delete;
    doc &operator=(const doc &) = delete;

    const opentlv_document_node_t *insert(const opentlv_document_node_t *parent,
                                          const opentlv_document_node_t *before, const bytes &tag,
                                          const bytes &payload = {})
    {
        const auto element = element_of(tag, payload);
        const opentlv_document_node_t *node = unchanged_node();
        EXPECT_EQ(OPENTLV_OK, opentlv_document_insert(document, parent, before, &element, &node));
        EXPECT_NE(unchanged_node(), node);
        return node;
    }

    const opentlv_document_node_t *append(const opentlv_document_node_t *parent, uint8_t tag,
                                          const bytes &payload = {})
    {
        return insert(parent, nullptr, {tag}, payload);
    }

    const opentlv_document_node_t *replace(const opentlv_document_node_t *node, const bytes &tag,
                                           const bytes &payload = {})
    {
        const auto element = element_of(tag, payload);
        const opentlv_document_node_t *replacement = unchanged_node();
        EXPECT_EQ(OPENTLV_OK, opentlv_document_replace(document, node, &element, &replacement));
        EXPECT_NE(unchanged_node(), replacement);
        return replacement;
    }

    void erase(const opentlv_document_node_t *node)
    {
        EXPECT_EQ(OPENTLV_OK, opentlv_document_erase(document, node));
    }

    uint64_t revision() const
    {
        uint64_t value = 0;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &value));
        return value;
    }

    heap storage;
    opentlv_allocator_t allocator = storage.allocator();
    size_t classified = 0;
    opentlv_document_t *document = nullptr;
};

const opentlv_document_node_t *first(const opentlv_document_t *document,
                                     const opentlv_document_node_t *parent)
{
    const opentlv_document_node_t *child = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, parent, &child));
    return child;
}

const opentlv_document_node_t *next(const opentlv_document_t *document,
                                    const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *sibling = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &sibling));
    return sibling;
}

const opentlv_document_node_t *parent_of(const opentlv_document_t *document,
                                         const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *parent = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_parent(document, node, &parent));
    return parent;
}

opentlv_kind_t kind_of(const opentlv_document_t *document, const opentlv_document_node_t *node)
{
    opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, node, &kind));
    return kind;
}

opentlv_element_t view(const opentlv_document_t *document, const opentlv_document_node_t *node)
{
    opentlv_element_t element{};
    EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node, &element));
    return element;
}

// The children of parent, or the roots, in order. Navigation tests check
// that both directions agree.
nodes children(const opentlv_document_t *document, const opentlv_document_node_t *parent)
{
    nodes result;
    for (auto node = first(document, parent); node; node = next(document, node)) {
        EXPECT_EQ(parent, parent_of(document, node));
        result.push_back(node);
    }
    return result;
}

// The first tag byte of each child, in order.
bytes tags(const opentlv_document_t *document, const opentlv_document_node_t *parent)
{
    bytes result;
    for (const auto node : children(document, parent)) {
        result.push_back(view(document, node).tag.data[0]);
    }
    return result;
}

// Everything that a failed edit must preserve: each node in depth-first
// order with its links, kind, owned bytes and view addresses, the private
// counts and the allocator's outstanding blocks.
struct node_state {
    const opentlv_document_node_t *node;
    fixture_node_t links;
    bytes tag, value;

    bool operator==(const node_state &other) const
    {
        const auto &a = links, &b = other.links;
        return node == other.node && a.parent == b.parent && a.prev == b.prev && a.next == b.next &&
               a.first_child == b.first_child && a.last_child == b.last_child &&
               a.value_size == b.value_size && a.kind == b.kind &&
               a.element.tag.data == b.element.tag.data &&
               a.element.value.data == b.element.value.data && tag == other.tag &&
               value == other.value;
    }
};

struct snapshot {
    std::vector<node_state> tree;
    size_t nodes, size;
    uint64_t revision;
    std::map<const void *, size_t> live;

    bool operator==(const snapshot &other) const
    {
        return tree == other.tree && nodes == other.nodes && size == other.size &&
               revision == other.revision && live == other.live;
    }
};

snapshot take(const doc &d)
{
    snapshot result{};
    // Depth-first without recursion: descend, else advance, else climb.
    for (auto node = first(d.document, nullptr); node;) {
        node_state state{node, {}, {}, {}};
        fixture_inspect_node(d.document, node, &state.links);
        const auto element = view(d.document, node);
        state.tag.assign(element.tag.data, element.tag.data + element.tag.size);
        state.value = copy(element.value);
        result.tree.push_back(state);
        if (state.links.first_child) {
            node = state.links.first_child;
            continue;
        }
        while (node && !next(d.document, node)) {
            node = parent_of(d.document, node);
        }
        node = node ? next(d.document, node) : nullptr;
    }
    fixture_document_t state{};
    fixture_inspect_document(d.document, &state);
    result.nodes = state.nodes;
    result.size = state.size;
    result.revision = state.revision;
    result.live = d.storage.live;
    return result;
}

size_t private_size(const opentlv_document_t *document)
{
    fixture_document_t state{};
    fixture_inspect_document(document, &state);
    return state.size;
}

size_t private_nodes(const opentlv_document_t *document)
{
    fixture_document_t state{};
    fixture_inspect_document(document, &state);
    return state.nodes;
}

// Expect an insertion to fail with result, preserving the document, its
// blocks and the output, without allocating. calls is how often it may call
// the classifier.
void expect_insert_error(doc &d, opentlv_result_t result, const opentlv_document_node_t *parent,
                         const opentlv_document_node_t *before, const opentlv_element_t *element,
                         size_t calls)
{
    const auto before_state = take(d);
    const auto requests = d.storage.requests;
    const auto classified = d.classified;
    const opentlv_document_node_t *node = unchanged_node();
    EXPECT_EQ(result, opentlv_document_insert(d.document, parent, before, element, &node));
    EXPECT_EQ(unchanged_node(), node);
    EXPECT_TRUE(before_state == take(d));
    EXPECT_EQ(requests, d.storage.requests);
    EXPECT_EQ(classified + calls, d.classified);
}

// Like expect_insert_error() for a replacement.
void expect_replace_error(doc &d, opentlv_result_t result, const opentlv_document_node_t *node,
                          const opentlv_element_t *element, size_t calls)
{
    const auto before_state = take(d);
    const auto requests = d.storage.requests;
    const auto classified = d.classified;
    const opentlv_document_node_t *replacement = unchanged_node();
    EXPECT_EQ(result, opentlv_document_replace(d.document, node, element, &replacement));
    EXPECT_EQ(unchanged_node(), replacement);
    EXPECT_TRUE(before_state == take(d));
    EXPECT_EQ(requests, d.storage.requests);
    EXPECT_EQ(classified + calls, d.classified);
}

// Every block of node's subtree, as the allocator recorded it.
std::map<const void *, size_t> subtree_blocks(const doc &d, const opentlv_document_node_t *node)
{
    std::map<const void *, size_t> blocks;
    std::vector<const opentlv_document_node_t *> pending{node};
    while (!pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        blocks.emplace(current, d.storage.live.at(current));
        for (const auto child : children(d.document, current)) {
            pending.push_back(child);
        }
    }
    return blocks;
}

std::map<const void *, size_t> without(std::map<const void *, size_t> live,
                                       const std::map<const void *, size_t> &removed)
{
    for (const auto &block : removed) {
        live.erase(block.first);
    }
    return live;
}

TEST(DocumentInsert, AppendsAndInsertsBeforeRootsAndChildrenInTheRequestedOrder)
{
    doc d;
    const auto created = d.storage.requests;
    const auto a = d.append(nullptr, container);
    const auto b = d.append(nullptr, 'B', {1, 2});
    const auto c = d.insert(nullptr, b, {'C'});
    EXPECT_EQ((nodes{a, c, b}), children(d.document, nullptr));
    EXPECT_EQ(nullptr, parent_of(d.document, c));

    const auto x = d.append(a, 'X');
    const auto y = d.append(a, 'Y');
    const auto z = d.insert(a, x, {'Z'});
    const auto w = d.insert(a, y, {'W'});
    EXPECT_EQ((nodes{z, x, w, y}), children(d.document, a));
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind_of(d.document, a));
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(d.document, b));

    // The handle output is optional. Duplicate tags are kept in order.
    const owned element{{'X'}};
    EXPECT_EQ(OPENTLV_OK, opentlv_document_insert(d.document, a, nullptr, &element.view, nullptr));
    EXPECT_EQ(bytes({'Z', 'X', 'W', 'Y', 'X'}), tags(d.document, a));
    EXPECT_EQ(bytes({container, 'C', 'B'}), tags(d.document, nullptr));
    EXPECT_EQ(8U, d.revision());
    EXPECT_EQ(8U, d.classified);
    EXPECT_EQ(created + 8, d.storage.requests);
    expect_accounting(d.document);
}

TEST(DocumentInsert, CopiesTheTagAndPayloadBeforeReturning)
{
    doc d;
    bytes tag{'P'}, payload{1, 2, 3};
    const auto node = d.insert(nullptr, nullptr, tag, payload);
    tag[0] = 'Q';
    std::fill(payload.begin(), payload.end(), 0xEE);
    auto element = view(d.document, node);
    EXPECT_EQ('P', element.tag.data[0]);
    EXPECT_EQ(bytes({1, 2, 3}), copy(element.value));
    // The views point into the node's own block, after its record.
    const auto *block = static_cast<const uint8_t *>(static_cast<const void *>(node));
    const auto block_size = d.storage.live.at(node);
    EXPECT_GT(element.tag.data, block);
    EXPECT_LE(element.value.data + element.value.size, block + block_size);

    // A copy of another node's bytes outlives that node.
    const auto borrowed = d.insert(nullptr, nullptr, {'R'}, {});
    const opentlv_element_t from_node{element.tag, element.value};
    const opentlv_document_node_t *duplicate = nullptr;
    EXPECT_EQ(OPENTLV_OK,
              opentlv_document_insert(d.document, nullptr, borrowed, &from_node, &duplicate));
    d.erase(node);
    element = view(d.document, duplicate);
    EXPECT_EQ('P', element.tag.data[0]);
    EXPECT_EQ(bytes({1, 2, 3}), copy(element.value));

    // An empty payload and a constructed node keep no value bytes.
    const auto empty = d.append(nullptr, 'E');
    EXPECT_EQ(0U, view(d.document, empty).value.size);
    EXPECT_NE(nullptr, view(d.document, empty).value.data);
    const auto open = d.append(nullptr, container);
    EXPECT_EQ(nullptr, view(d.document, open).value.data);
    EXPECT_EQ(0U, view(d.document, open).value.size);
    expect_accounting(d.document);
}

TEST(DocumentInsert, ClassifiesEachTagOnceAndKeepsTheKind)
{
    doc d;
    const auto open = d.append(nullptr, 0x2F);
    EXPECT_EQ(1U, d.classified);
    const auto leaf = d.append(open, 0x30);
    EXPECT_EQ(2U, d.classified);
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind_of(d.document, open));
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(d.document, leaf));
    // Reads and erasing never classify.
    (void)tags(d.document, open);
    d.erase(leaf);
    EXPECT_EQ(2U, d.classified);
}

TEST(DocumentInsert, RejectsArgumentsAndElementsInTheDocumentedOrder)
{
    doc d, other;
    const auto open = d.append(nullptr, container);
    const auto child = d.append(open, 'C');
    const auto grandparent = d.append(open, container);
    const auto grandchild = d.append(grandparent, 'G');
    const auto root = d.append(nullptr, 'R', {7});
    const auto foreign = other.append(nullptr, container);
    static const uint8_t unread = 0;
    const owned valid{{'V'}};
    const opentlv_element_t null_tag{{nullptr, 1}, {nullptr, 0}};
    const opentlv_element_t null_value{{&unread, 1}, {nullptr, 1}};
    const opentlv_element_t wide_tag{{&unread, 2}, {nullptr, 0}};
    const opentlv_element_t no_tag{{nullptr, 0}, {nullptr, 0}};
    const opentlv_element_t too_long{{&unread, 1}, {&unread, 256}};

    // 1. Null arguments, before any handle check.
    expect_insert_error(d, OPENTLV_ERR_NULL_ARG, nullptr, nullptr, nullptr, 0);
    expect_insert_error(d, OPENTLV_ERR_NULL_ARG, foreign, nullptr, nullptr, 0);
    const opentlv_document_node_t *node = unchanged_node();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_insert(nullptr, open, nullptr, &valid.view, &node));
    EXPECT_EQ(unchanged_node(), node);

    // 2. Handles and positions, before the element.
    for (const auto element : {&valid.view, &null_tag}) {
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, foreign, nullptr, element, 0);
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, nullptr, foreign, element, 0);
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, root, nullptr, element, 0);
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, child, nullptr, element, 0);
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, open, root, element, 0);
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, nullptr, child, element, 0);
        expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, open, grandchild, element, 0);
    }

    // 3. The element, in the order of opentlv_fixed_format_element_size, before classifying.
    expect_insert_error(d, OPENTLV_ERR_NULL_ARG, open, nullptr, &null_tag, 0);
    expect_insert_error(d, OPENTLV_ERR_INVALID_TAG_SIZE, open, nullptr, &no_tag, 0);
    expect_insert_error(d, OPENTLV_ERR_INVALID_TAG_SIZE, open, nullptr, &wide_tag, 0);
    expect_insert_error(d, OPENTLV_ERR_NULL_ARG, open, nullptr, &null_value, 0);
    expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, open, nullptr, &too_long, 0);
    const uint8_t reject = rejected;
    const opentlv_element_t rejected_too_long{{&reject, 1}, {&unread, 256}};
    expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, open, nullptr, &rejected_too_long, 0);
    {
        doc huge(widest);
        // The header and the payload together exceed SIZE_MAX.
        const opentlv_element_t overflowing{{&unread, 1}, {&unread, SIZE_MAX - 8}};
        expect_insert_error(huge, OPENTLV_ERR_OVERFLOW, nullptr, nullptr, &overflowing, 0);
        if constexpr (sizeof(size_t) < sizeof(opentlv_size_t)) {
            const opentlv_element_t native{{&unread, 1}, {&unread, opentlv_size_t{SIZE_MAX} + 1}};
            expect_insert_error(huge, OPENTLV_ERR_NATIVE_SIZE, nullptr, nullptr, &native, 0);
        }
    }

    // 4. Classification, once, before any limit or allocation.
    const owned rejected_element{{rejected}};
    const owned ending{{ends}};
    const owned unknown{{unclassified}};
    const owned constructed_payload{{container}, {1}};
    expect_insert_error(d, OPENTLV_ERR_NESTING, open, nullptr, &rejected_element.view, 1);
    expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, open, nullptr, &ending.view, 1);
    expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, open, nullptr, &unknown.view, 1);
    expect_insert_error(d, OPENTLV_ERR_INVALID_ARG, open, nullptr, &constructed_payload.view, 1);
    EXPECT_EQ(5U, d.revision());
}

TEST(DocumentInsert, LimitsTheDepthOfConstructedNodes)
{
    doc d(one_byte, {2, SIZE_MAX, SIZE_MAX});
    const auto root = d.append(nullptr, container);
    const auto middle = d.append(root, container);
    const owned open{{container}};
    expect_insert_error(d, OPENTLV_ERR_DEPTH, middle, nullptr, &open.view, 1);
    // A primitive node can be a child of any constructed node.
    d.append(middle, 'P');

    doc flat(one_byte, {0, 1, 2});
    expect_insert_error(flat, OPENTLV_ERR_DEPTH, nullptr, nullptr, &open.view, 1);
    flat.append(nullptr, 'P');
    // Depth precedes the length, node and size checks.
    expect_insert_error(flat, OPENTLV_ERR_DEPTH, nullptr, nullptr, &open.view, 1);
}

TEST(DocumentInsert, KeepsTheOutermostAncestorWithinTheLengthField)
{
    doc d;
    const auto root = d.append(nullptr, container);
    const auto inner = d.append(root, container);
    d.append(inner, 'A', bytes(200));
    d.append(inner, 'B', bytes(49));
    // The root's value is now 255 bytes, the most a one-byte length allows,
    // although the inner node's value is only 253 bytes.
    const owned empty{{'C'}};
    expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, inner, nullptr, &empty.view, 1);
    expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, root, nullptr, &empty.view, 1);
    // A root has no ancestor, so its own payload is the only bound.
    d.append(nullptr, 'D', bytes(255));
    const auto fresh = d.append(nullptr, container);
    // The new element alone, 257 bytes, cannot fit an empty parent.
    const bytes full(255);
    const owned largest{{'E'}, full};
    expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, fresh, nullptr, &largest.view, 1);
    expect_accounting(d.document);

    // An eight-byte length leaves only size_t to bound the outermost value.
    doc huge(widest);
    const auto big = huge.append(nullptr, container);
    // 9 header bytes plus the value make the root's encoding SIZE_MAX - 10.
    fixture_grow(huge.document, big, SIZE_MAX - 19);
    EXPECT_EQ(SIZE_MAX - 10, private_size(huge.document));
    // A 10-byte child makes the root's encoding exactly SIZE_MAX.
    huge.append(big, 'F', {1});
    EXPECT_EQ(SIZE_MAX, private_size(huge.document));
    const owned again{{'G'}};
    expect_insert_error(huge, OPENTLV_ERR_OVERFLOW, big, nullptr, &again.view, 1);
    huge.erase(big);
    EXPECT_EQ(0U, private_size(huge.document));
}

TEST(DocumentInsert, ReportsFixedWireOverflowBeforeNativeOverflow)
{
    const opentlv_fixed_format_t format{{1}, {sizeof(size_t), OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    doc d(format);
    const auto root = d.append(nullptr, container);
    const size_t header = 1 + sizeof(size_t);
    fixture_grow(d.document, root, SIZE_MAX - header);
    const owned child{{'A'}, {1}};
    expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, root, nullptr, &child.view, 1);
}

TEST(DocumentInsert, LimitsTheLiveNodesAndTheEncodedSize)
{
    const owned empty{{'N'}};
    {
        doc d(one_byte, {SIZE_MAX, 3, SIZE_MAX});
        const auto root = d.append(nullptr, container);
        d.append(root, 'A');
        const auto b = d.append(root, 'B');
        expect_insert_error(d, OPENTLV_ERR_LIMIT, root, nullptr, &empty.view, 1);
        expect_insert_error(d, OPENTLV_ERR_LIMIT, nullptr, nullptr, &empty.view, 1);
        d.erase(b);
        d.append(nullptr, 'C');
        EXPECT_EQ(3U, private_nodes(d.document));
    }
    {
        doc d(one_byte, {SIZE_MAX, SIZE_MAX, 10});
        d.append(nullptr, 'A', {1, 2, 3});
        const auto root = d.append(nullptr, container);
        d.append(root, 'B', {4});
        EXPECT_EQ(10U, private_size(d.document));
        expect_insert_error(d, OPENTLV_ERR_LIMIT, nullptr, nullptr, &empty.view, 1);
        expect_insert_error(d, OPENTLV_ERR_LIMIT, root, nullptr, &empty.view, 1);
        // An element larger than max_size never fits.
        doc small(one_byte, {SIZE_MAX, SIZE_MAX, 4});
        const owned large{{'L'}, {1, 2, 3}};
        expect_insert_error(small, OPENTLV_ERR_LIMIT, nullptr, nullptr, &large.view, 1);
    }
    {
        // Zero limits allow only an empty document.
        doc none(one_byte, {SIZE_MAX, 0, SIZE_MAX});
        expect_insert_error(none, OPENTLV_ERR_LIMIT, nullptr, nullptr, &empty.view, 1);
        doc nothing(one_byte, {SIZE_MAX, SIZE_MAX, 0});
        expect_insert_error(nothing, OPENTLV_ERR_LIMIT, nullptr, nullptr, &empty.view, 1);
    }
    {
        // The wire length precedes the node limit.
        doc d(one_byte, {SIZE_MAX, 2, SIZE_MAX});
        const auto root = d.append(nullptr, container);
        d.append(root, 'A', bytes(253));
        expect_insert_error(d, OPENTLV_ERR_INVALID_LENGTH, root, nullptr, &empty.view, 1);
    }
    // An encoding longer than SIZE_MAX exceeds every max_size.
    doc huge(widest);
    const auto big = huge.append(nullptr, container);
    fixture_grow(huge.document, big, SIZE_MAX - 9 - 9);
    EXPECT_EQ(SIZE_MAX - 9, private_size(huge.document));
    huge.append(nullptr, 'A');
    EXPECT_EQ(SIZE_MAX, private_size(huge.document));
    expect_insert_error(huge, OPENTLV_ERR_LIMIT, nullptr, nullptr, &empty.view, 1);
}

TEST(DocumentInsert, RejectsAnUnrepresentableBlockWithoutCallingTheAllocator)
{
    // The classifier reads the first tag byte. No other byte is read, because
    // the block size check precedes allocation.
    static const uint8_t unread = 'U';
    {
        // The header is exactly SIZE_MAX bytes, so the tag alone overflows a block.
        doc d({{SIZE_MAX - 8}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}});
        const opentlv_element_t element{{&unread, SIZE_MAX - 8}, {nullptr, 0}};
        expect_insert_error(d, OPENTLV_ERR_ALLOCATION, nullptr, nullptr, &element, 1);
    }
    // The encoding is exactly SIZE_MAX bytes, but the block adds the node's record.
    doc d(widest);
    const opentlv_element_t element{{&unread, 1}, {&unread, SIZE_MAX - 9}};
    expect_insert_error(d, OPENTLV_ERR_ALLOCATION, nullptr, nullptr, &element, 1);
    const auto node = d.append(nullptr, 'A', {1});
    expect_replace_error(d, OPENTLV_ERR_ALLOCATION, node, &element, 1);
}

TEST(DocumentErase, RemovesANodeWithItsDescendantsAndReleasesTheirBlocks)
{
    doc d;
    const auto a = d.append(nullptr, container);
    const auto b = d.append(nullptr, 'B', {1});
    const auto c = d.append(nullptr, container);
    const auto a1 = d.append(a, 'X');
    const auto a2 = d.append(a, container);
    d.append(a2, 'Y', {2, 3});
    const auto a3 = d.append(a, 'Z');
    const auto c1 = d.append(c, 'W');
    const auto requests = d.storage.requests;
    const auto classified = d.classified;

    // A nested subtree among siblings.
    auto expected = without(d.storage.live, subtree_blocks(d, a2));
    d.erase(a2);
    EXPECT_EQ(expected, d.storage.live);
    EXPECT_EQ((nodes{a1, a3}), children(d.document, a));
    EXPECT_EQ(9U, d.revision());
    expect_accounting(d.document);

    // The only child, leaving an empty constructed parent.
    d.erase(c1);
    EXPECT_EQ(nodes{}, children(d.document, c));
    // The first root with its children, then the last root.
    expected = without(d.storage.live, subtree_blocks(d, a));
    d.erase(a);
    EXPECT_EQ(expected, d.storage.live);
    d.erase(c);
    EXPECT_EQ((nodes{b}), children(d.document, nullptr));
    EXPECT_EQ(bytes({1}), copy(view(d.document, b).value));
    expect_accounting(d.document);
    d.erase(b);
    EXPECT_EQ(nodes{}, children(d.document, nullptr));
    EXPECT_EQ(0U, private_size(d.document));
    EXPECT_EQ(0U, private_nodes(d.document));
    // Only the document's own record remains.
    EXPECT_EQ(1U, d.storage.live.size());
    EXPECT_EQ(13U, d.revision());
    // Erasing never allocates or classifies.
    EXPECT_EQ(requests, d.storage.requests);
    EXPECT_EQ(classified, d.classified);
}

TEST(DocumentErase, KeepsTheHandlesAndViewsOfEveryOtherNode)
{
    doc d;
    const auto root = d.append(nullptr, container);
    const auto left = d.append(root, 'L', {1, 2});
    const auto middle = d.append(root, container);
    d.append(middle, 'M', {3});
    const auto right = d.append(root, 'R', {4});
    const auto left_view = view(d.document, left);
    const auto right_view = view(d.document, right);
    d.erase(middle);
    EXPECT_EQ((nodes{left, right}), children(d.document, root));
    EXPECT_EQ(right, next(d.document, left));
    EXPECT_EQ(left_view.value.data, view(d.document, left).value.data);
    EXPECT_EQ(right_view.value.data, view(d.document, right).value.data);
    EXPECT_EQ(bytes({1, 2}), copy(view(d.document, left).value));
    EXPECT_EQ(bytes({4}), copy(view(d.document, right).value));
}

TEST(DocumentErase, RejectsNullArgumentsAndHandlesOfAnotherDocument)
{
    doc d, other;
    const auto node = d.append(nullptr, 'A');
    const auto foreign = other.append(nullptr, 'B');
    const auto before = take(d);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_erase(nullptr, node));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_erase(d.document, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_erase(nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_erase(d.document, foreign));
    EXPECT_TRUE(before == take(d));
    EXPECT_EQ(1U, other.revision());
    EXPECT_EQ(1U, private_nodes(other.document));
}

TEST(DocumentReplace, PutsTheNewNodeInTheOldPositionAndCanChangeItsKind)
{
    doc d;
    const auto a = d.append(nullptr, 'A');
    const auto b = d.append(nullptr, container);
    const auto c = d.append(nullptr, 'C');
    const auto b1 = d.append(b, 'X');
    const auto b2 = d.append(b, container);
    d.append(b2, 'Y', {5});
    const auto b3 = d.append(b, 'Z');
    const auto classified = d.classified;

    // A nested constructed node becomes primitive and releases its children.
    auto expected = without(d.storage.live, subtree_blocks(d, b2));
    const auto p = d.replace(b2, {'P'}, {9, 8});
    EXPECT_EQ((nodes{b1, p, b3}), children(d.document, b));
    EXPECT_EQ(b, parent_of(d.document, p));
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(d.document, p));
    EXPECT_EQ(bytes({9, 8}), copy(view(d.document, p).value));
    expected.emplace(p, d.storage.live.at(p));
    EXPECT_EQ(expected, d.storage.live);
    expect_accounting(d.document);

    // The first and last children, and the first and last roots.
    const auto q = d.replace(b1, {container});
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind_of(d.document, q));
    const auto r = d.replace(b3, {'R'});
    EXPECT_EQ((nodes{q, p, r}), children(d.document, b));
    const auto s = d.replace(a, {'S'}, {1});
    const auto t = d.replace(c, {container});
    EXPECT_EQ((nodes{s, b, t}), children(d.document, nullptr));
    // A root with its children, without the optional output.
    const owned element{{'U'}};
    expected = without(d.storage.live, subtree_blocks(d, b));
    EXPECT_EQ(OPENTLV_OK, opentlv_document_replace(d.document, b, &element.view, nullptr));
    const auto replacement = next(d.document, s);
    expected.emplace(replacement, d.storage.live.at(replacement));
    EXPECT_EQ(expected, d.storage.live);
    EXPECT_EQ(bytes({'S', 'U', container}), tags(d.document, nullptr));
    EXPECT_EQ(classified + 6, d.classified);
    EXPECT_EQ(7U + 6U, d.revision());
    expect_accounting(d.document);
}

TEST(DocumentReplace, CopiesBytesBorrowedFromTheReplacedNode)
{
    doc d;
    const auto root = d.append(nullptr, container);
    const auto node = d.append(root, 'A', {1, 2, 3, 4});
    const auto sibling = d.append(root, 'B');
    // The replacement reuses the old tag and the tail of the old payload.
    auto old = view(d.document, node);
    const opentlv_element_t borrowed{old.tag, {old.value.data + 1, 3}};
    const opentlv_document_node_t *replacement = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_replace(d.document, node, &borrowed, &replacement));
    const auto copied = view(d.document, replacement);
    EXPECT_EQ('A', copied.tag.data[0]);
    EXPECT_EQ(bytes({2, 3, 4}), copy(copied.value));
    EXPECT_EQ((nodes{replacement, sibling}), children(d.document, root));
    // The same element, borrowed whole.
    const auto whole = d.replace(replacement, {'C'}, {7});
    old = view(d.document, whole);
    EXPECT_EQ(OPENTLV_OK, opentlv_document_replace(d.document, whole, &old, &replacement));
    EXPECT_EQ('C', view(d.document, replacement).tag.data[0]);
    EXPECT_EQ(bytes({7}), copy(view(d.document, replacement).value));
    expect_accounting(d.document);
}

TEST(DocumentReplace, ChecksLimitsAsIfTheOldSubtreeHadBeenRemoved)
{
    {
        // A full document: 4 nodes and 13 bytes.
        doc d(one_byte, {SIZE_MAX, 4, 13});
        const auto root = d.append(nullptr, container);
        const auto a = d.append(root, 'A', {1, 2, 3, 4, 5});
        const auto b = d.append(root, container);
        d.append(b, 'C');
        EXPECT_EQ(13U, private_size(d.document));
        // The same size, then a smaller node for a three-node subtree.
        d.replace(a, {'D'}, {5, 4, 3, 2, 1});
        EXPECT_EQ(13U, private_size(d.document));
        const auto smaller = d.replace(root, {'E'}, {1});
        EXPECT_EQ(1U, private_nodes(d.document));
        EXPECT_EQ(3U, private_size(d.document));
        // A node larger than the room left after removing the old one.
        const owned large{{'F'}, bytes(12)};
        expect_replace_error(d, OPENTLV_ERR_LIMIT, smaller, &large.view, 1);
        d.replace(smaller, {'G'}, bytes(11));
        EXPECT_EQ(13U, private_size(d.document));
    }
    {
        // The root's value is 255 bytes, the most its length allows.
        doc d;
        const auto root = d.append(nullptr, container);
        const auto a = d.append(root, 'A', bytes(200));
        d.append(root, 'B', bytes(51));
        const auto c = d.replace(a, {'C'}, bytes(200));
        const owned larger{{'D'}, bytes(201)};
        expect_replace_error(d, OPENTLV_ERR_INVALID_LENGTH, c, &larger.view, 1);
        // A replaced root has no ancestor to bound.
        d.replace(root, {'E'}, bytes(255));
    }
    {
        doc d(one_byte, {1, SIZE_MAX, SIZE_MAX});
        const auto root = d.append(nullptr, container);
        const auto leaf = d.append(root, 'A');
        const owned open{{container}};
        expect_replace_error(d, OPENTLV_ERR_DEPTH, leaf, &open.view, 1);
        // The root is at depth 0, so it can stay constructed.
        d.replace(root, {container});
    }
    // An ancestor's encoding past SIZE_MAX overflows before the size limit.
    doc huge(widest);
    const auto big = huge.append(nullptr, container);
    const auto leaf = huge.append(big, 'A', {1});
    // The root's value becomes SIZE_MAX - 10 and its encoding SIZE_MAX - 1.
    fixture_grow(huge.document, big, SIZE_MAX - 20);
    EXPECT_EQ(SIZE_MAX - 1, private_size(huge.document));
    // One more byte makes the encoding exactly SIZE_MAX.
    huge.replace(leaf, {'B'}, {1, 2});
    const owned larger{{'C'}, {1, 2, 3}};
    expect_replace_error(huge, OPENTLV_ERR_OVERFLOW, first(huge.document, big), &larger.view, 1);
}

TEST(DocumentReplace, RejectsArgumentsAndElementsInTheDocumentedOrder)
{
    doc d, other;
    const auto root = d.append(nullptr, container);
    const auto node = d.append(root, 'A', {1});
    const auto foreign = other.append(nullptr, 'B');
    static const uint8_t unread = 0;
    const owned valid{{'V'}};
    const opentlv_element_t null_tag{{nullptr, 1}, {nullptr, 0}};
    const opentlv_element_t wide_tag{{&unread, 2}, {nullptr, 0}};
    const opentlv_element_t too_long{{&unread, 1}, {&unread, 256}};

    expect_replace_error(d, OPENTLV_ERR_NULL_ARG, nullptr, &valid.view, 0);
    expect_replace_error(d, OPENTLV_ERR_NULL_ARG, node, nullptr, 0);
    expect_replace_error(d, OPENTLV_ERR_NULL_ARG, foreign, nullptr, 0);
    const opentlv_document_node_t *replacement = unchanged_node();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_replace(nullptr, node, &valid.view, &replacement));
    EXPECT_EQ(unchanged_node(), replacement);
    expect_replace_error(d, OPENTLV_ERR_INVALID_ARG, foreign, &valid.view, 0);
    expect_replace_error(d, OPENTLV_ERR_INVALID_ARG, foreign, &null_tag, 0);
    expect_replace_error(d, OPENTLV_ERR_NULL_ARG, node, &null_tag, 0);
    expect_replace_error(d, OPENTLV_ERR_INVALID_TAG_SIZE, node, &wide_tag, 0);
    expect_replace_error(d, OPENTLV_ERR_INVALID_LENGTH, node, &too_long, 0);
    const owned rejected_element{{rejected}};
    const owned ending{{ends}};
    const owned unknown{{unclassified}};
    const owned constructed_payload{{container}, {1}};
    expect_replace_error(d, OPENTLV_ERR_NESTING, node, &rejected_element.view, 1);
    expect_replace_error(d, OPENTLV_ERR_INVALID_ARG, node, &ending.view, 1);
    expect_replace_error(d, OPENTLV_ERR_INVALID_ARG, node, &unknown.view, 1);
    expect_replace_error(d, OPENTLV_ERR_INVALID_ARG, root, &constructed_payload.view, 1);
    EXPECT_EQ(1U, other.revision());
}

// One step of an editing sequence. It returns the handle it creates, if any.
using edit = std::function<opentlv_result_t(doc &, const opentlv_document_node_t **)>;

TEST(DocumentEdits, AFailedAllocationAtEachPointPreservesTheDocument)
{
    doc d;
    std::vector<const opentlv_document_node_t *> made;
    const auto at = [&made](size_t index) { return made.at(index); };
    using handle = std::function<const opentlv_document_node_t *()>;
    const auto insert = [](const handle &parent, const handle &before, const bytes &tag,
                           const bytes &payload) {
        return edit([=](doc &target, const opentlv_document_node_t **node) {
            const auto element = element_of(tag, payload);
            return opentlv_document_insert(target.document, parent(), before(), &element, node);
        });
    };
    const auto replace = [](const handle &node, const bytes &tag, const bytes &payload) {
        return edit([=](doc &target, const opentlv_document_node_t **replacement) {
            const auto element = element_of(tag, payload);
            return opentlv_document_replace(target.document, node(), &element, replacement);
        });
    };
    const auto none = [] { return static_cast<const opentlv_document_node_t *>(nullptr); };
    const std::vector<edit> steps{
        insert(none, none, {container}, {}),                                   // 0: root
        insert([&] { return at(0); }, none, {'A'}, {1, 2}),                    // 1
        insert([&] { return at(0); }, [&] { return at(1); }, {container}, {}), // 2
        insert([&] { return at(2); }, none, {'B'}, {3}),                       // 3
        insert(none, [&] { return at(0); }, {'C'}, {4, 5, 6}),                 // 4
        replace([&] { return at(1); }, {'D'}, {7}),                            // 5
        replace([&] { return at(2); }, {'E'}, {}),                             // 6
        replace([&] { return at(4); }, {container}, {}),                       // 7
        insert([&] { return at(7); }, none, {'F'}, {8}),                       // 8
        replace([&] { return at(0); }, {'G'}, {9}),                            // 9
    };
    for (const auto &step : steps) {
        const auto before = take(d);
        const auto classified = d.classified;
        d.storage.fail_at = d.storage.requests;
        const opentlv_document_node_t *node = unchanged_node();
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION, step(d, &node));
        EXPECT_EQ(unchanged_node(), node);
        EXPECT_TRUE(before == take(d));
        EXPECT_EQ(d.storage.fail_at + 1, d.storage.requests);
        EXPECT_EQ(classified + 1, d.classified);
        d.storage.fail_at = SIZE_MAX;
        EXPECT_EQ(OPENTLV_OK, step(d, &node));
        made.push_back(node);
        expect_accounting(d.document);
    }
    EXPECT_EQ(steps.size(), d.storage.failures);
    EXPECT_EQ(steps.size(), d.revision());
    EXPECT_EQ(bytes({container, 'G'}), tags(d.document, nullptr));
    EXPECT_EQ(bytes({'F'}), tags(d.document, at(7)));
}

TEST(DocumentEdits, CountOnlySuccessfulEditsInTheRevision)
{
    doc d, other;
    const auto root = d.append(nullptr, container);
    const auto child = d.append(root, 'A');
    EXPECT_EQ(2U, d.revision());
    const auto foreign = other.append(nullptr, 'B');
    const owned valid{{'V'}};
    const opentlv_element_t invalid{{nullptr, 1}, {nullptr, 0}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert(d.document, child, nullptr, &valid.view, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace(d.document, child, &invalid, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_erase(d.document, foreign));
    (void)tags(d.document, root);
    EXPECT_EQ(2U, d.revision());
    const auto replaced = d.replace(child, {'C'});
    EXPECT_EQ(3U, d.revision());
    d.erase(replaced);
    EXPECT_EQ(4U, d.revision());
    d.erase(root);
    EXPECT_EQ(5U, d.revision());
    EXPECT_EQ(1U, other.revision());
}

TEST(DocumentEdits, EditTreesAThousandNodesDeepAndWide)
{
    constexpr size_t count = 1000;
    doc d(wide);
    nodes chain;
    const opentlv_document_node_t *parent = nullptr;
    for (size_t i = 0; i < count; ++i) {
        parent = d.append(parent, container);
        chain.push_back(parent);
    }
    // The deepest insertion checks every ancestor.
    d.append(chain.back(), 'L', {1});
    EXPECT_EQ(count + 1, private_nodes(d.document));
    expect_accounting(d.document);
    // Replacing the middle releases the lower half without recursion.
    const auto requests = d.storage.requests;
    const auto middle = d.replace(chain[count / 2], {'M'});
    EXPECT_EQ(count / 2 + 1, private_nodes(d.document));
    // The live blocks are the nodes and the document's own record.
    EXPECT_EQ(count / 2 + 2, d.storage.live.size());
    EXPECT_EQ(requests + 1, d.storage.requests);
    EXPECT_EQ(chain[count / 2 - 1], parent_of(d.document, middle));
    expect_accounting(d.document);
    d.erase(chain.front());
    EXPECT_EQ(1U, d.storage.live.size());
    EXPECT_EQ(0U, private_size(d.document));

    const auto root = d.append(nullptr, container);
    nodes row;
    for (size_t i = 0; i < count; ++i) {
        row.push_back(d.append(root, static_cast<uint8_t>(i % 0x10)));
    }
    // Replace the even children, then erase the odd ones.
    for (size_t i = 0; i < count; i += 2) {
        row[i] = d.replace(row[i], {'E'}, {static_cast<uint8_t>(i)});
    }
    for (size_t i = 1; i < count; i += 2) {
        d.erase(row[i]);
    }
    nodes even;
    for (size_t i = 0; i < count; i += 2) {
        even.push_back(row[i]);
    }
    EXPECT_EQ(even, children(d.document, root));
    EXPECT_EQ(count / 2 + 2, d.storage.live.size());
    expect_accounting(d.document);
    d.erase(root);
    EXPECT_EQ(1U, d.storage.live.size());
    EXPECT_EQ(0U, private_nodes(d.document));
}

} // namespace
