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
using nodes = std::vector<const opentlv_document_node_t *>;
using document_test::heap;
using document_test::make_options;

constexpr uint8_t container = 0x20;

// A handle that a failed call must leave unchanged. It is never dereferenced.
const opentlv_document_node_t *unchanged_node()
{
    static int marker;
    return reinterpret_cast<const opentlv_document_node_t *>(&marker);
}

bytes copy(const opentlv_tag_t &tag)
{
    return {tag.data, tag.data + tag.size};
}

bytes copy(const opentlv_value_t &value)
{
    return value.size == 0 ? bytes{} : bytes{value.data, value.data + value.size};
}

// A document built with the storage fixture, so the reads are tested apart
// from the editing functions.
// The allocator checks every block, and the classifier counts calls, when
// the test ends.
struct tree {
    explicit tree(const opentlv_fixed_format_t &format = document_test::one_byte)
    {
        const auto options = make_options(&allocator, &classified, format);
        EXPECT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));
    }

    ~tree()
    {
        opentlv_document_destroy(document);
        EXPECT_TRUE(storage.live.empty());
        EXPECT_EQ(storage.requests, storage.releases);
        EXPECT_EQ(0U, classified);
    }

    tree(const tree &) = delete;
    tree &operator=(const tree &) = delete;

    const opentlv_document_node_t *insert(const opentlv_document_node_t *parent,
                                          const opentlv_document_node_t *before, const bytes &tag,
                                          const bytes &payload = {},
                                          opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE)
    {
        const opentlv_element_t element{
            {tag.data(), tag.size()}, {payload.empty() ? nullptr : payload.data(), payload.size()}};
        const opentlv_document_node_t *node = nullptr;
        EXPECT_EQ(OPENTLV_OK, fixture_insert(document, parent, before, &element, kind, &node));
        return node;
    }

    const opentlv_document_node_t *open(const opentlv_document_node_t *parent,
                                        const opentlv_document_node_t *before = nullptr,
                                        uint8_t tag = container)
    {
        return insert(parent, before, {tag}, {}, OPENTLV_KIND_CONSTRUCTED);
    }

    heap storage;
    opentlv_allocator_t allocator = storage.allocator();
    size_t classified = 0;
    opentlv_document_t *document = nullptr;
};

// Successful public reads. Each output starts as a marker, so a call that
// stores nothing fails the comparison.
const opentlv_document_node_t *first(const opentlv_document_t *document,
                                     const opentlv_document_node_t *parent)
{
    const opentlv_document_node_t *child = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, parent, &child));
    return child;
}

const opentlv_document_node_t *last(const opentlv_document_t *document,
                                    const opentlv_document_node_t *parent)
{
    const opentlv_document_node_t *child = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_last_child(document, parent, &child));
    return child;
}

const opentlv_document_node_t *next(const opentlv_document_t *document,
                                    const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *sibling = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &sibling));
    return sibling;
}

const opentlv_document_node_t *prev(const opentlv_document_t *document,
                                    const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *sibling = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_prev_sibling(document, node, &sibling));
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
    opentlv_kind_t other = OPENTLV_KIND_CONSTRUCTED;
    // Two starting values show that the call stores the kind.
    EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, node, &kind));
    EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, node, &other));
    EXPECT_EQ(kind, other);
    return kind;
}

opentlv_element_t element_of(const opentlv_document_t *document,
                             const opentlv_document_node_t *node)
{
    static const uint8_t marker = 0xEE;
    opentlv_element_t element{{&marker, 7}, {&marker, 9}};
    EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node, &element));
    return element;
}

const opentlv_document_node_t *find(const opentlv_document_t *document,
                                    const opentlv_document_node_t *parent,
                                    const opentlv_document_node_t *after, const bytes &tag)
{
    const opentlv_tag_t view{tag.data(), tag.size()};
    const opentlv_document_node_t *match = unchanged_node();
    EXPECT_EQ(OPENTLV_OK, opentlv_document_find_child(document, parent, after, &view, &match));
    return match;
}

// Every direct child of parent with tag, repeating the lookup after each match.
nodes find_all(const opentlv_document_t *document, const opentlv_document_node_t *parent,
               const bytes &tag)
{
    nodes found;
    for (auto match = find(document, parent, nullptr, tag); match;
         match = find(document, parent, match, tag)) {
        found.push_back(match);
    }
    return found;
}

// The children of parent, or the roots, following next from the first and
// prev from the last, which must agree. Each must report parent.
nodes children(const opentlv_document_t *document, const opentlv_document_node_t *parent)
{
    nodes forward, backward;
    for (auto node = first(document, parent); node; node = next(document, node)) {
        EXPECT_EQ(parent, parent_of(document, node));
        forward.push_back(node);
    }
    for (auto node = last(document, parent); node; node = prev(document, node)) {
        backward.push_back(node);
    }
    std::reverse(backward.begin(), backward.end());
    EXPECT_EQ(forward, backward);
    return forward;
}

// The first tag byte of each child, in document order.
bytes tags(const opentlv_document_t *document, const opentlv_document_node_t *parent)
{
    bytes result;
    for (const auto node : children(document, parent)) {
        result.push_back(element_of(document, node).tag.data[0]);
    }
    return result;
}

TEST(DocumentNavigation, AnEmptyDocumentHasNoRoots)
{
    tree t;
    EXPECT_EQ(nullptr, first(t.document, nullptr));
    EXPECT_EQ(nullptr, last(t.document, nullptr));
    EXPECT_EQ(nullptr, find(t.document, nullptr, nullptr, {0x01}));
    EXPECT_EQ(nodes{}, children(t.document, nullptr));
}

TEST(DocumentNavigation, WalksRootsAndChildrenInInsertionOrderBothWays)
{
    tree t;
    const auto b = t.insert(nullptr, nullptr, {'B'});
    const auto parent = t.open(nullptr, b);
    const auto a = t.insert(nullptr, parent, {'A'});
    const auto z = t.insert(parent, nullptr, {'z'});
    const auto x = t.insert(parent, z, {'x'});
    const auto inner = t.open(parent, z);
    const auto duplicate = t.insert(parent, nullptr, {'x'});
    const auto grandchild = t.insert(inner, nullptr, {'g'}, {1});

    // Nothing is sorted, and the navigation returns the inserted handles.
    EXPECT_EQ((nodes{a, parent, b}), children(t.document, nullptr));
    EXPECT_EQ((bytes{'A', container, 'B'}), tags(t.document, nullptr));
    EXPECT_EQ((nodes{x, inner, z, duplicate}), children(t.document, parent));
    EXPECT_EQ((bytes{'x', container, 'z', 'x'}), tags(t.document, parent));
    EXPECT_EQ(nodes{grandchild}, children(t.document, inner));

    EXPECT_EQ(a, first(t.document, nullptr));
    EXPECT_EQ(b, last(t.document, nullptr));
    EXPECT_EQ(nullptr, prev(t.document, a));
    EXPECT_EQ(nullptr, next(t.document, b));
    EXPECT_EQ(nullptr, parent_of(t.document, parent));
    // Siblings stay within their parent: the last child does not lead to b.
    EXPECT_EQ(nullptr, next(t.document, duplicate));
    EXPECT_EQ(nullptr, prev(t.document, x));
    EXPECT_EQ(nullptr, next(t.document, grandchild));
    EXPECT_EQ(nullptr, prev(t.document, grandchild));
    EXPECT_EQ(inner, parent_of(t.document, grandchild));
    EXPECT_EQ(parent, parent_of(t.document, inner));
    EXPECT_EQ(grandchild, first(t.document, inner));
    EXPECT_EQ(grandchild, last(t.document, inner));
}

TEST(DocumentNavigation, PrimitiveAndEmptyConstructedNodesHaveNoChildren)
{
    tree t;
    const auto primitive = t.insert(nullptr, nullptr, {0x01}, {1, 2});
    const auto empty = t.open(nullptr);
    for (const auto node : {primitive, empty}) {
        EXPECT_EQ(nullptr, first(t.document, node));
        EXPECT_EQ(nullptr, last(t.document, node));
        EXPECT_EQ(nullptr, find(t.document, node, nullptr, {0x01}));
        EXPECT_EQ(nullptr, find(t.document, node, nullptr, {container}));
    }
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(t.document, primitive));
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind_of(t.document, empty));
}

TEST(DocumentElement, ViewsTheOwnedTagAndPayload)
{
    tree t({{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}});
    bytes tag{0x9F, 0x01}, payload{0xAA, 0xBB, 0xCC};
    const auto node = t.insert(nullptr, nullptr, tag, payload);
    std::fill(tag.begin(), tag.end(), 0x00);
    std::fill(payload.begin(), payload.end(), 0x00);

    const auto element = element_of(t.document, node);
    EXPECT_EQ((bytes{0x9F, 0x01}), copy(element.tag));
    EXPECT_EQ((bytes{0xAA, 0xBB, 0xCC}), copy(element.value));
    EXPECT_NE(tag.data(), element.tag.data);
    EXPECT_NE(payload.data(), element.value.data);
    // The views borrow the node's own bytes.
    fixture_node_t state{};
    fixture_inspect_node(t.document, node, &state);
    EXPECT_EQ(state.element.tag.data, element.tag.data);
    EXPECT_EQ(state.element.value.data, element.value.data);

    const auto empty = element_of(t.document, t.insert(nullptr, nullptr, {0x9F, 0x02}));
    EXPECT_EQ((bytes{0x9F, 0x02}), copy(empty.tag));
    EXPECT_EQ(0U, empty.value.size);
}

TEST(DocumentElement, AConstructedNodeHasAnEmptyValueEvenWithChildren)
{
    tree t;
    const auto parent = t.open(nullptr);
    const auto child = t.insert(parent, nullptr, {0x01}, {1, 2, 3});
    const auto element = element_of(t.document, parent);
    EXPECT_EQ((bytes{container}), copy(element.tag));
    EXPECT_EQ(nullptr, element.value.data);
    EXPECT_EQ(0U, element.value.size);
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind_of(t.document, parent));
    EXPECT_EQ((bytes{1, 2, 3}), copy(element_of(t.document, child).value));
}

TEST(DocumentElement, ViewsAndHandlesSurviveEditsElsewhereInTheTree)
{
    tree t;
    const auto parent = t.open(nullptr);
    const auto node = t.insert(parent, nullptr, {0x05}, {7, 8, 9});
    const auto view = element_of(t.document, node);

    // Siblings on both sides, parent's siblings, and a released subtree.
    const auto before = t.open(parent, node);
    t.insert(before, nullptr, {0x06}, {1});
    const auto after = t.insert(parent, nullptr, {0x07});
    t.open(nullptr, parent);
    t.insert(nullptr, nullptr, {0x08});
    fixture_release(t.document, before);

    const auto again = element_of(t.document, node);
    EXPECT_EQ(view.tag.data, again.tag.data);
    EXPECT_EQ(view.value.data, again.value.data);
    EXPECT_EQ((bytes{0x05}), copy(view.tag));
    EXPECT_EQ((bytes{7, 8, 9}), copy(view.value));
    EXPECT_EQ((nodes{node, after}), children(t.document, parent));
    EXPECT_EQ(parent, parent_of(t.document, node));
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(t.document, node));
}

TEST(DocumentLookup, FindsEachDirectChildWithTheTagInOrder)
{
    tree t;
    const auto parent = t.open(nullptr);
    const auto one = t.insert(parent, nullptr, {0x01}, {0});
    const auto two = t.insert(parent, nullptr, {0x02});
    const auto again = t.insert(parent, nullptr, {0x01}, {1});
    const auto inner = t.open(parent);
    const auto nested = t.insert(inner, nullptr, {0x03});
    t.insert(inner, nullptr, {0x01}, {9});
    const auto third = t.insert(parent, nullptr, {0x01}, {2});
    const auto three = t.insert(parent, nullptr, {0x03});

    // Duplicates in order, without the grandchild of the same tag.
    EXPECT_EQ((nodes{one, again, third}), find_all(t.document, parent, {0x01}));
    EXPECT_EQ(three, find(t.document, parent, nullptr, {0x03}));
    EXPECT_EQ(nested, find(t.document, inner, nullptr, {0x03}));
    EXPECT_EQ(inner, find(t.document, parent, nullptr, {container}));
    EXPECT_EQ(nodes{two}, find_all(t.document, parent, {0x02}));
    // The search starts after the given child, never before it.
    EXPECT_EQ(nullptr, find(t.document, parent, again, {0x02}));
    EXPECT_EQ(third, find(t.document, parent, inner, {0x01}));
    EXPECT_EQ(nullptr, find(t.document, parent, three, {0x03}));
    EXPECT_EQ(nullptr, find(t.document, parent, nullptr, {0x04}));
    // Lookup reads the children without changing them.
    EXPECT_EQ((bytes{0x01, 0x02, 0x01, container, 0x01, 0x03}), tags(t.document, parent));
}

TEST(DocumentLookup, SearchesTheRootsWhenTheParentIsNull)
{
    tree t;
    const auto a = t.insert(nullptr, nullptr, {0x01});
    const auto parent = t.open(nullptr);
    t.insert(parent, nullptr, {0x01});
    const auto b = t.insert(nullptr, nullptr, {0x01});
    EXPECT_EQ((nodes{a, b}), find_all(t.document, nullptr, {0x01}));
    EXPECT_EQ(parent, find(t.document, nullptr, a, {container}));
    EXPECT_EQ(nullptr, find(t.document, nullptr, parent, {container}));
}

TEST(DocumentLookup, ComparesEveryTagByte)
{
    tree t({{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}});
    const auto a = t.insert(nullptr, nullptr, {0x9F, 0x01});
    const auto b = t.insert(nullptr, nullptr, {0x9F, 0x02});
    const auto swapped = t.insert(nullptr, nullptr, {0x01, 0x9F});
    const auto duplicate = t.insert(nullptr, nullptr, {0x9F, 0x01});
    EXPECT_EQ((nodes{a, duplicate}), find_all(t.document, nullptr, {0x9F, 0x01}));
    EXPECT_EQ(nodes{b}, find_all(t.document, nullptr, {0x9F, 0x02}));
    EXPECT_EQ(nodes{swapped}, find_all(t.document, nullptr, {0x01, 0x9F}));
    EXPECT_EQ(nullptr, find(t.document, nullptr, nullptr, {0x9F, 0x03}));
    EXPECT_EQ(nullptr, find(t.document, nullptr, nullptr, {0x01, 0x01}));
}

TEST(DocumentReadArguments, RejectsNullArgumentsAndPreservesTheOutputs)
{
    tree t;
    const auto node = t.insert(nullptr, nullptr, {0x01}, {1});
    const opentlv_document_node_t *out = unchanged_node();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_first_child(nullptr, nullptr, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_first_child(t.document, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_last_child(nullptr, nullptr, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_last_child(t.document, node, nullptr));
    using read = opentlv_result_t (*)(const opentlv_document_t *, const opentlv_document_node_t *,
                                      const opentlv_document_node_t **);
    for (const read function :
         {opentlv_document_next_sibling, opentlv_document_prev_sibling, opentlv_document_parent}) {
        EXPECT_EQ(OPENTLV_ERR_NULL_ARG, function(nullptr, node, &out));
        EXPECT_EQ(OPENTLV_ERR_NULL_ARG, function(t.document, nullptr, &out));
        EXPECT_EQ(OPENTLV_ERR_NULL_ARG, function(t.document, node, nullptr));
    }
    EXPECT_EQ(unchanged_node(), out);

    opentlv_kind_t kind = OPENTLV_KIND_CONSTRUCTED;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_kind(nullptr, node, &kind));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_kind(t.document, nullptr, &kind));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_kind(t.document, node, nullptr));
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind);

    const uint8_t marker = 0xEE;
    opentlv_element_t element{{&marker, 7}, {&marker, 9}};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_element(nullptr, node, &element));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_element(t.document, nullptr, &element));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_element(t.document, node, nullptr));
    EXPECT_EQ(&marker, element.tag.data);
    EXPECT_EQ(7U, element.tag.size);
    EXPECT_EQ(&marker, element.value.data);
    EXPECT_EQ(9U, element.value.size);

    const uint8_t byte = 0x01;
    const opentlv_tag_t tag{&byte, 1}, missing{nullptr, 1};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_find_child(nullptr, nullptr, nullptr, &tag, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_find_child(t.document, nullptr, nullptr, nullptr, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_find_child(t.document, nullptr, nullptr, &tag, nullptr));
    // Null tag bytes with a nonzero size, as in opentlv_fixed_format_element_size.
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_find_child(t.document, nullptr, nullptr, &missing, &out));
    EXPECT_EQ(unchanged_node(), out);
}

TEST(DocumentReadArguments, RejectsATagOfTheWrongWidth)
{
    tree t;
    const auto node = t.insert(nullptr, nullptr, {0x01});
    const uint8_t data[] = {0x01, 0x01};
    const opentlv_document_node_t *out = unchanged_node();
    for (const opentlv_tag_t tag :
         {opentlv_tag_t{data, 2}, opentlv_tag_t{data, 0}, opentlv_tag_t{nullptr, 0}}) {
        EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
                  opentlv_document_find_child(t.document, nullptr, nullptr, &tag, &out))
            << tag.size;
        EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
                  opentlv_document_find_child(t.document, nullptr, node, &tag, &out));
    }
    // Null bytes take precedence over the width.
    const opentlv_tag_t missing{nullptr, 2};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_find_child(t.document, nullptr, nullptr, &missing, &out));
    EXPECT_EQ(unchanged_node(), out);
}

TEST(DocumentReadArguments, RejectsAHandleOfAnotherDocument)
{
    tree t, other;
    const auto root = t.open(nullptr);
    const auto child = t.open(root);
    const auto grandchild = t.insert(child, nullptr, {0x01});
    const auto primitive = t.insert(nullptr, nullptr, {0x02});
    const auto foreign = other.open(nullptr);
    const auto foreign_child = other.insert(foreign, nullptr, {0x01});

    const opentlv_document_node_t *out = unchanged_node();
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_first_child(t.document, foreign, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_last_child(t.document, foreign, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_next_sibling(t.document, foreign, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_prev_sibling(t.document, foreign_child, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_parent(t.document, foreign_child, &out));
    opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_kind(t.document, foreign, &kind));
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind);
    const uint8_t marker = 0xEE;
    opentlv_element_t element{{&marker, 7}, {&marker, 9}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_element(t.document, foreign, &element));
    EXPECT_EQ(&marker, element.tag.data);
    EXPECT_EQ(9U, element.value.size);

    const uint8_t byte = 0x01;
    const opentlv_tag_t tag{&byte, 1};
    const struct {
        const opentlv_document_node_t *parent;
        const opentlv_document_node_t *after;
    } invalid[] = {
        {foreign, nullptr},       // A parent of another document.
        {nullptr, foreign},       // A root of another document.
        {foreign, foreign_child}, // Both belong to another document.
        {root, grandchild},       // A grandchild of parent.
        {root, primitive},        // A root, with a parent.
        {nullptr, child},         // A child, without a parent.
        {primitive, child},       // A primitive parent has no children.
        {child, root},            // The parent's own parent.
    };
    for (const auto &check : invalid) {
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_document_find_child(t.document, check.parent, check.after, &tag, &out));
    }
    // The handles are checked before the tag, and null arguments before both.
    const opentlv_tag_t wide{&byte, 2}, missing{nullptr, 1};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_find_child(t.document, foreign, nullptr, &wide, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_find_child(t.document, root, grandchild, &missing, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_find_child(t.document, foreign, nullptr, nullptr, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_next_sibling(t.document, foreign, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_element(nullptr, foreign, &element));
    EXPECT_EQ(unchanged_node(), out);

    // Each document still answers for its own nodes.
    EXPECT_EQ(foreign_child, first(other.document, foreign));
    EXPECT_EQ(child, find(t.document, root, nullptr, {container}));
}

using link_map = std::map<const opentlv_document_node_t *, std::vector<const void *>>;

// The links and owned bytes of first, its siblings and their descendants.
void snapshot(const opentlv_document_t *document, const opentlv_document_node_t *first,
              link_map &links)
{
    for (auto node = first; node;) {
        fixture_node_t state{};
        fixture_inspect_node(document, node, &state);
        links[node] = {state.parent,
                       state.prev,
                       state.next,
                       state.first_child,
                       state.last_child,
                       state.element.tag.data,
                       state.element.value.data};
        snapshot(document, state.first_child, links);
        node = state.next;
    }
}

link_map snapshot(const opentlv_document_t *document)
{
    fixture_document_t state{};
    fixture_inspect_document(document, &state);
    link_map links;
    snapshot(document, state.first, links);
    return links;
}

TEST(DocumentReads, NeverAllocateReleaseClassifyOrChangeTheDocument)
{
    tree t;
    const auto root = t.open(nullptr);
    const auto inner = t.open(root);
    t.insert(inner, nullptr, {0x01}, {1, 2});
    t.insert(root, nullptr, {0x01});
    t.insert(nullptr, nullptr, {0x02}, {3});

    fixture_document_t before{};
    fixture_inspect_document(t.document, &before);
    const auto links = snapshot(t.document);
    const auto requests = t.storage.requests;
    const auto releases = t.storage.releases;
    const auto live = t.storage.live;

    // Every successful and failing read of every node.
    const uint8_t byte = 0x01;
    const opentlv_tag_t tag{&byte, 1}, wide{&byte, 2};
    for (const auto &entry : links) {
        const auto node = entry.first;
        children(t.document, node);
        find_all(t.document, node, {0x01});
        kind_of(t.document, node);
        element_of(t.document, node);
        const opentlv_document_node_t *out = nullptr;
        EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
                  opentlv_document_find_child(t.document, node, nullptr, &wide, &out));
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_document_find_child(t.document, node, node, &tag, &out));
    }
    children(t.document, nullptr);
    find_all(t.document, nullptr, {0x02});
    uint64_t revision = 1;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(t.document, &revision));
    EXPECT_EQ(0U, revision);

    EXPECT_EQ(requests, t.storage.requests);
    EXPECT_EQ(releases, t.storage.releases);
    EXPECT_EQ(live, t.storage.live);
    EXPECT_EQ(links, snapshot(t.document));
    fixture_document_t after{};
    fixture_inspect_document(t.document, &after);
    EXPECT_EQ(before.first, after.first);
    EXPECT_EQ(before.last, after.last);
    EXPECT_EQ(before.nodes, after.nodes);
    EXPECT_EQ(before.size, after.size);
    EXPECT_EQ(before.revision, after.revision);
}

TEST(DocumentNavigation, ClimbsAndWalksTreesAThousandNodesDeepAndWide)
{
    constexpr size_t count = 1000;
    tree t;
    const opentlv_document_node_t *deepest = nullptr;
    for (size_t depth = 0; depth < count; ++depth) {
        deepest = t.open(deepest);
    }
    const auto leaf = t.insert(deepest, nullptr, {0x01});
    const auto top = first(t.document, nullptr);

    size_t levels = 0;
    for (auto node = parent_of(t.document, leaf); node; node = parent_of(t.document, node)) {
        ++levels;
        EXPECT_EQ(node == top, parent_of(t.document, node) == nullptr);
    }
    EXPECT_EQ(count, levels);
    levels = 0;
    auto node = top;
    for (; kind_of(t.document, node) == OPENTLV_KIND_CONSTRUCTED; node = first(t.document, node)) {
        ++levels;
    }
    EXPECT_EQ(leaf, node);
    EXPECT_EQ(count, levels);

    const auto wide = t.open(nullptr);
    nodes inserted;
    for (size_t index = 0; index < count; ++index) {
        inserted.push_back(t.insert(wide, nullptr, {0x02}));
    }
    const auto unique = t.insert(wide, nullptr, {0x03});
    EXPECT_EQ(inserted, find_all(t.document, wide, {0x02}));
    EXPECT_EQ(unique, find(t.document, wide, nullptr, {0x03}));
    inserted.push_back(unique);
    EXPECT_EQ(inserted, children(t.document, wide));
}

} // namespace
