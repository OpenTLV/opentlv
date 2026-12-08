#include "fixture.h"
#include "heap.hpp"

#include <opentlv/document/document.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;
using document_test::heap;
using document_test::make_options;

constexpr uint8_t container = 0x20;

fixture_document_t inspect(const tlv_document_t *document)
{
    fixture_document_t state{};
    fixture_inspect_document(document, &state);
    return state;
}

fixture_node_t inspect(const tlv_document_t *document, const tlv_node_t *node)
{
    fixture_node_t state{};
    fixture_inspect_node(document, node, &state);
    return state;
}

bytes copy(const tlv_tag_t &tag)
{
    return {tag.data, tag.data + tag.size};
}

bytes copy(const tlv_value_t &value)
{
    return value.size == 0 ? bytes{} : bytes{value.data, value.data + value.size};
}

// A document whose allocator checks every block when the test ends.
struct tree {
    explicit tree(const tlv_fixed_format_t &format = document_test::one_byte)
    {
        const auto options = make_options(&allocator, &classified, format);
        EXPECT_EQ(TLV_OK, tlv_document_create(&options, &document));
    }

    ~tree()
    {
        tlv_document_destroy(document);
        EXPECT_TRUE(storage.live.empty());
        EXPECT_EQ(storage.requests - (storage.fail_at < storage.requests ? 1 : 0),
                  storage.releases);
        EXPECT_EQ(0U, classified);
    }

    tree(const tree &) = delete;
    tree &operator=(const tree &) = delete;

    const tlv_node_t *insert(const tlv_node_t *parent, const tlv_node_t *before, const bytes &tag,
                             const bytes &payload = {}, tlv_kind_t kind = TLV_KIND_PRIMITIVE)
    {
        const tlv_element_t element{{tag.data(), tag.size()},
                                    {payload.empty() ? nullptr : payload.data(), payload.size()}};
        const tlv_node_t *node = nullptr;
        EXPECT_EQ(TLV_OK, fixture_insert(document, parent, before, &element, kind, &node));
        return node;
    }

    const tlv_node_t *open(const tlv_node_t *parent, uint8_t tag)
    {
        return insert(parent, nullptr, {tag}, {}, TLV_KIND_CONSTRUCTED);
    }

    // The first tag byte of each node, following next from the first node
    // and prev from the last node, which must agree.
    bytes order(const tlv_node_t *parent)
    {
        const tlv_node_t *first = nullptr, *last = nullptr;
        if (parent) {
            const auto state = inspect(document, parent);
            first = state.first_child;
            last = state.last_child;
        } else {
            const auto state = inspect(document);
            first = state.first;
            last = state.last;
        }
        bytes forward, backward;
        for (auto node = first; node; node = inspect(document, node).next) {
            const auto state = inspect(document, node);
            EXPECT_EQ(parent, state.parent);
            forward.push_back(state.element.tag.data[0]);
        }
        for (auto node = last; node; node = inspect(document, node).prev) {
            backward.push_back(inspect(document, node).element.tag.data[0]);
        }
        std::reverse(backward.begin(), backward.end());
        EXPECT_EQ(forward, backward);
        return forward;
    }

    heap storage;
    tlv_allocator_t allocator = storage.allocator();
    size_t classified = 0;
    tlv_document_t *document = nullptr;
};

// Recompute every node's encoded size from its children, independently of
// the sizes that the document maintains, and check each stored value. The
// walk keeps its own stack, so a deep tree cannot exhaust the thread's stack.
void expect_accounting(const tree &t)
{
    const auto state = inspect(t.document);
    struct open_node {
        const tlv_node_t *node;
        size_t value; // Encoded size of the children measured so far.
    };
    std::vector<open_node> open; // Constructed ancestors of the next node.
    size_t size = 0, nodes = 0;
    const auto add = [&](size_t encoded) { (open.empty() ? size : open.back().value) += encoded; };
    for (auto node = state.first; node || !open.empty();) {
        if (!node) {
            // Every child of the innermost open node has been measured.
            const auto finished = open.back();
            open.pop_back();
            const auto parent = inspect(t.document, finished.node);
            EXPECT_EQ(finished.value, parent.value_size);
            add(state.header_size + finished.value);
            node = parent.next;
            continue;
        }
        const auto current = inspect(t.document, node);
        ++nodes;
        if (current.kind == TLV_KIND_CONSTRUCTED) {
            open.push_back({node, 0});
            node = current.first_child;
            continue;
        }
        add(state.header_size + current.value_size);
        node = current.next;
    }
    EXPECT_EQ(size, state.size);
    EXPECT_EQ(nodes, state.nodes);
}

TEST(DocumentStorage, CopiesTheOptionsAndStartsEmpty)
{
    heap storage;
    size_t classified = 0;
    auto allocator = storage.allocator();
    const tlv_fixed_format_t format{{2}, {3, TLV_BYTE_ORDER_LITTLE_ENDIAN}};
    auto options = make_options(&allocator, &classified, format);
    options.max_depth = 3;
    options.max_nodes = 5;
    options.max_size = 7;
    tlv_document_t *document = nullptr;
    ASSERT_EQ(TLV_OK, tlv_document_create(&options, &document));
    options = {};
    allocator = {};

    const auto state = inspect(document);
    EXPECT_EQ(2U, state.format.identifier.size);
    EXPECT_EQ(3U, state.format.length.size);
    EXPECT_EQ(TLV_BYTE_ORDER_LITTLE_ENDIAN, state.format.length.byte_order);
    EXPECT_EQ(&document_test::count_classify, state.classifier.classify);
    EXPECT_EQ(&classified, state.classifier.context);
    EXPECT_EQ(&heap::allocate, state.allocator.allocate);
    EXPECT_EQ(&heap::release, state.allocator.release);
    EXPECT_EQ(&storage, state.allocator.context);
    EXPECT_EQ(3U, state.max_depth);
    EXPECT_EQ(5U, state.max_nodes);
    EXPECT_EQ(7U, state.max_size);
    EXPECT_EQ(5U, state.header_size);
    EXPECT_EQ(nullptr, state.first);
    EXPECT_EQ(nullptr, state.last);
    EXPECT_EQ(0U, state.nodes);
    EXPECT_EQ(0U, state.size);
    EXPECT_EQ(0U, state.revision);
    tlv_document_destroy(document);
    EXPECT_TRUE(storage.live.empty());
}

TEST(DocumentStorage, CopiesTheTagAndPayloadIntoOneBlockPerNode)
{
    tree t({{2}, {1, TLV_BYTE_ORDER_BIG_ENDIAN}});
    bytes tag{0x9F, 0x01}, payload{0xAA, 0xBB, 0xCC};
    const auto node = t.insert(nullptr, nullptr, tag, payload);
    ASSERT_NE(nullptr, node);
    EXPECT_EQ(2U, t.storage.requests);

    const auto state = inspect(t.document, node);
    EXPECT_EQ(t.document, state.document);
    EXPECT_EQ(TLV_KIND_PRIMITIVE, state.kind);
    EXPECT_EQ(3U, state.value_size);
    // The owned bytes follow the node in its single block.
    EXPECT_EQ(static_cast<const void *>(node), state.block);
    ASSERT_EQ(1U, t.storage.live.count(node));
    EXPECT_EQ(t.storage.live.at(node), state.block_size);
    const auto *first = static_cast<const uint8_t *>(state.block);
    EXPECT_GT(state.element.tag.data, first);
    EXPECT_EQ(state.element.tag.data + 2, state.element.value.data);
    EXPECT_EQ(first + state.block_size, state.element.value.data + 3);

    // Changing the caller's bytes leaves the copies unchanged.
    std::fill(tag.begin(), tag.end(), 0xEE);
    std::fill(payload.begin(), payload.end(), 0xEE);
    EXPECT_EQ((bytes{0x9F, 0x01}), copy(state.element.tag));
    EXPECT_EQ((bytes{0xAA, 0xBB, 0xCC}), copy(state.element.value));
}

TEST(DocumentStorage, StoresAnEmptyPayloadAndAConstructedNodeWithoutValueBytes)
{
    tree t;
    const auto empty = t.insert(nullptr, nullptr, {0x01});
    const auto parent = t.open(nullptr, container);

    const auto primitive = inspect(t.document, empty);
    EXPECT_EQ(TLV_KIND_PRIMITIVE, primitive.kind);
    EXPECT_EQ(0U, primitive.element.value.size);
    EXPECT_EQ(primitive.element.tag.data + 1, primitive.element.value.data);

    const auto constructed = inspect(t.document, parent);
    EXPECT_EQ(TLV_KIND_CONSTRUCTED, constructed.kind);
    EXPECT_EQ((bytes{container}), copy(constructed.element.tag));
    EXPECT_EQ(nullptr, constructed.element.value.data);
    EXPECT_EQ(0U, constructed.element.value.size);
    EXPECT_EQ(nullptr, constructed.first_child);
    EXPECT_EQ(nullptr, constructed.last_child);
    // Both blocks hold the record and the tag alone.
    EXPECT_EQ(primitive.block_size, constructed.block_size);
    EXPECT_EQ(t.storage.live.at(empty), primitive.block_size);
    EXPECT_EQ(t.storage.live.at(parent), constructed.block_size);
}

TEST(DocumentStorage, CopiesBytesBorrowedFromAnotherNode)
{
    tree t;
    const auto source = t.insert(nullptr, nullptr, {0x05}, {1, 2, 3, 4});
    const auto borrowed = inspect(t.document, source).element;
    const tlv_node_t *node = nullptr;
    ASSERT_EQ(TLV_OK,
              fixture_insert(t.document, nullptr, nullptr, &borrowed, TLV_KIND_PRIMITIVE, &node));

    const auto state = inspect(t.document, node);
    EXPECT_NE(borrowed.tag.data, state.element.tag.data);
    EXPECT_NE(borrowed.value.data, state.element.value.data);
    EXPECT_EQ(copy(borrowed.tag), copy(state.element.tag));
    EXPECT_EQ(copy(borrowed.value), copy(state.element.value));
}

TEST(DocumentStorage, LinksRootsAndChildrenInTheRequestedOrder)
{
    tree t;
    const auto b = t.insert(nullptr, nullptr, {'B'});
    const auto d = t.insert(nullptr, nullptr, {'D'});
    t.insert(nullptr, d, {'C'});
    t.insert(nullptr, b, {'A'});
    EXPECT_EQ((bytes{'A', 'B', 'C', 'D'}), t.order(nullptr));

    const auto parent = t.insert(nullptr, b, {container}, {}, TLV_KIND_CONSTRUCTED);
    EXPECT_EQ((bytes{'A', container, 'B', 'C', 'D'}), t.order(nullptr));
    EXPECT_EQ(bytes{}, t.order(parent));
    const auto y = t.insert(parent, nullptr, {'y'});
    t.insert(parent, y, {'x'});
    t.insert(parent, nullptr, {'z'});
    // Duplicate tags keep their insertion positions.
    t.insert(parent, y, {'y'});
    EXPECT_EQ((bytes{'x', 'y', 'y', 'z'}), t.order(parent));
    EXPECT_EQ((bytes{'A', container, 'B', 'C', 'D'}), t.order(nullptr));
    expect_accounting(t);
}

TEST(DocumentAccounting, AddsEachNodesEncodedSizeToEveryAncestor)
{
    // One tag byte and a two-byte length make a three-byte header.
    tree t({{1}, {2, TLV_BYTE_ORDER_BIG_ENDIAN}});
    const auto root = t.open(nullptr, container);
    EXPECT_EQ(3U, inspect(t.document).size);
    const auto middle = t.open(root, container);
    EXPECT_EQ(3U, inspect(t.document, root).value_size);
    t.insert(middle, nullptr, {0x01}, {1, 2, 3, 4});
    EXPECT_EQ(7U, inspect(t.document, middle).value_size);
    EXPECT_EQ(10U, inspect(t.document, root).value_size);
    EXPECT_EQ(13U, inspect(t.document).size);
    EXPECT_EQ(3U, inspect(t.document).nodes);

    t.insert(nullptr, nullptr, {0x02}, {5, 6});
    t.insert(root, middle, {0x03});
    EXPECT_EQ(13U, inspect(t.document, root).value_size);
    EXPECT_EQ(7U, inspect(t.document, middle).value_size);
    EXPECT_EQ(21U, inspect(t.document).size);
    EXPECT_EQ(5U, inspect(t.document).nodes);
    expect_accounting(t);
}

TEST(DocumentStorage, AFailedNodeAllocationChangesNothing)
{
    tree t;
    const auto root = t.open(nullptr, container);
    const auto child = t.insert(root, nullptr, {0x01}, {9});
    const auto before = inspect(t.document);
    const auto parent = inspect(t.document, root);
    const auto live = t.storage.live;

    t.storage.fail_at = t.storage.requests;
    const uint8_t tag = 0x02, payload = 0x07;
    const tlv_element_t element{{&tag, 1}, {&payload, 1}};
    const tlv_node_t *node = child;
    EXPECT_EQ(TLV_ERR_ALLOCATION,
              fixture_insert(t.document, root, nullptr, &element, TLV_KIND_PRIMITIVE, &node));
    EXPECT_EQ(child, node);
    EXPECT_EQ(t.storage.fail_at + 1, t.storage.requests);
    EXPECT_EQ(live, t.storage.live);

    const auto after = inspect(t.document);
    EXPECT_EQ(before.first, after.first);
    EXPECT_EQ(before.last, after.last);
    EXPECT_EQ(before.nodes, after.nodes);
    EXPECT_EQ(before.size, after.size);
    EXPECT_EQ(before.revision, after.revision);
    EXPECT_EQ(parent.first_child, inspect(t.document, root).first_child);
    EXPECT_EQ(parent.last_child, inspect(t.document, root).last_child);
    EXPECT_EQ(parent.value_size, inspect(t.document, root).value_size);
    expect_accounting(t);
}

TEST(DocumentStorage, RejectsAnUnrepresentableBlockWithoutCallingTheAllocator)
{
    // The bytes are never read, because the size check precedes allocation.
    static const uint8_t unread = 0;
    {
        // The header is exactly SIZE_MAX bytes, so the tag alone overflows a block.
        tree t({{SIZE_MAX - 8}, {8, TLV_BYTE_ORDER_BIG_ENDIAN}});
        const tlv_element_t element{{&unread, SIZE_MAX - 8}, {nullptr, 0}};
        for (const auto kind : {TLV_KIND_PRIMITIVE, TLV_KIND_CONSTRUCTED}) {
            const tlv_node_t *node = nullptr;
            EXPECT_EQ(TLV_ERR_ALLOCATION,
                      fixture_insert(t.document, nullptr, nullptr, &element, kind, &node));
            EXPECT_EQ(nullptr, node);
        }
        EXPECT_EQ(1U, t.storage.requests);
        EXPECT_EQ(0U, inspect(t.document).nodes);
    }
    tree t;
    const tlv_element_t element{{&unread, 1}, {&unread, SIZE_MAX}};
    const tlv_node_t *node = nullptr;
    EXPECT_EQ(TLV_ERR_ALLOCATION,
              fixture_insert(t.document, nullptr, nullptr, &element, TLV_KIND_PRIMITIVE, &node));
    EXPECT_EQ(nullptr, node);
    EXPECT_EQ(1U, t.storage.requests);
    EXPECT_EQ(0U, inspect(t.document).size);
}

// Every block of node's subtree with its size, as the allocator recorded it.
void subtree_blocks(const tree &t, const tlv_node_t *node, std::map<const void *, size_t> &blocks)
{
    const auto state = inspect(t.document, node);
    blocks.emplace(state.block, t.storage.live.at(node));
    for (auto child = state.first_child; child; child = inspect(t.document, child).next) {
        subtree_blocks(t, child, blocks);
    }
}

// Release node's subtree and check that only its blocks were released, each once.
void release(tree &t, const tlv_node_t *node)
{
    std::map<const void *, size_t> released;
    subtree_blocks(t, node, released);
    auto expected = t.storage.live;
    for (const auto &block : released) {
        expected.erase(block.first);
    }
    const auto releases = t.storage.releases;
    fixture_release(t.document, node);
    EXPECT_EQ(expected, t.storage.live);
    EXPECT_EQ(releases + released.size(), t.storage.releases);
}

void expect_links(const tree &t, const tlv_node_t *node, const tlv_node_t *parent,
                  const tlv_node_t *prev, const tlv_node_t *next, const tlv_node_t *first_child,
                  const tlv_node_t *last_child)
{
    const auto state = inspect(t.document, node);
    EXPECT_EQ(parent, state.parent);
    EXPECT_EQ(prev, state.prev);
    EXPECT_EQ(next, state.next);
    EXPECT_EQ(first_child, state.first_child);
    EXPECT_EQ(last_child, state.last_child);
}

TEST(DocumentStorage, ReleasesASubtreeWithoutChangingTheSurvivingNodes)
{
    tree t;
    const auto root = t.open(nullptr, container);
    const auto a = t.open(root, container);
    const auto leaf = t.insert(a, nullptr, {'l'}, {1});
    const auto b = t.open(root, container);
    const auto c = t.insert(root, nullptr, {'c'}, {2});
    const auto other = t.insert(nullptr, nullptr, {'r'});
    // The released subtree has several children, with grandchildren in the middle one.
    t.insert(b, nullptr, {'x'}, {3});
    const auto y = t.open(b, container);
    t.insert(y, nullptr, {'p'});
    t.insert(y, nullptr, {'q'}, {4, 5});
    t.insert(b, nullptr, {'z'});
    const auto root_size = inspect(t.document, root).value_size;
    const auto a_size = inspect(t.document, a).value_size;

    release(t, b);
    expect_links(t, root, nullptr, nullptr, other, a, c);
    expect_links(t, a, root, nullptr, c, leaf, leaf);
    expect_links(t, leaf, a, nullptr, nullptr, nullptr, nullptr);
    expect_links(t, c, root, a, nullptr, nullptr, nullptr);
    expect_links(t, other, nullptr, root, nullptr, nullptr, nullptr);
    // Releasing never touches the counts; unlinking callers adjust them.
    EXPECT_EQ(root_size, inspect(t.document, root).value_size);
    EXPECT_EQ(a_size, inspect(t.document, a).value_size);
    EXPECT_EQ('r', inspect(t.document, other).element.tag.data[0]);

    // A root with children and a following sibling.
    release(t, root);
    EXPECT_EQ(other, inspect(t.document).first);
    EXPECT_EQ(other, inspect(t.document).last);
    expect_links(t, other, nullptr, nullptr, nullptr, nullptr, nullptr);
    // Only the document record and the remaining root are outstanding.
    EXPECT_EQ(2U, t.storage.live.size());
    EXPECT_EQ(1U, t.storage.live.count(other));
}

TEST(DocumentDestroy, ReleasesEveryNodeOfDeepAndWideTreesExactlyOnce)
{
    constexpr size_t count = 1000;
    tree t;
    const tlv_node_t *parent = nullptr;
    for (size_t depth = 0; depth < count; ++depth) {
        parent = t.open(parent, container);
    }
    t.insert(parent, nullptr, {0x01}, {1, 2, 3});
    const auto wide = t.open(nullptr, container);
    for (size_t index = 0; index < count; ++index) {
        t.insert(wide, nullptr, {0x02}, bytes(index % 4, 0x5A));
    }
    t.insert(nullptr, nullptr, {0x03});
    EXPECT_EQ(2 * count + 3, inspect(t.document).nodes);
    expect_accounting(t);

    const auto requests = t.storage.requests;
    tlv_document_destroy(t.document);
    t.document = nullptr;
    EXPECT_EQ(requests, t.storage.releases);
    EXPECT_TRUE(t.storage.live.empty());
}

TEST(DocumentDestroy, ReleasesNodesThroughTheDefaultAllocator)
{
    size_t classified = 0;
    const auto options = make_options(nullptr, &classified);
    tlv_document_t *document = nullptr;
    ASSERT_EQ(TLV_OK, tlv_document_create(&options, &document));
    const uint8_t tag = container, payload[] = {1, 2};
    const tlv_element_t outer{{&tag, 1}, {nullptr, 0}}, inner{{&tag, 1}, {payload, 2}};
    const tlv_node_t *root = nullptr, *leaf = nullptr;
    ASSERT_EQ(TLV_OK,
              fixture_insert(document, nullptr, nullptr, &outer, TLV_KIND_CONSTRUCTED, &root));
    ASSERT_EQ(TLV_OK, fixture_insert(document, root, nullptr, &inner, TLV_KIND_PRIMITIVE, &leaf));
    EXPECT_EQ(root, inspect(document, leaf).parent);
    // Sanitizers and Memcheck report any block that destruction leaves behind.
    tlv_document_destroy(document);
    EXPECT_EQ(0U, classified);
}

} // namespace
