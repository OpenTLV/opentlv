#include <opentlv/document/document.hpp>

#include "heap.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <memory>
#include <type_traits>
#include <utility>

namespace {

using namespace opentlv;

static_assert(std::is_nothrow_default_constructible_v<document>);
static_assert(std::is_nothrow_move_constructible_v<document>);
static_assert(std::is_nothrow_move_assignable_v<document>);
static_assert(std::is_nothrow_destructible_v<document>);
static_assert(!std::is_copy_constructible_v<document> && !std::is_copy_assignable_v<document>);
static_assert(std::is_trivially_copyable_v<document_node>);
static_assert(std::is_trivially_copyable_v<const_document_node>);
static_assert(std::is_convertible_v<document_node, const_document_node>);
static_assert(!std::is_convertible_v<const_document_node, document_node>);
static_assert(document_node{} == const_document_node{});
static_assert(!document_node{} && !const_document_node{});

// Check overload resolution with both input handles and the actual output lvalue.
template<typename Owner, typename Parent, typename After, typename Out, typename = void>
constexpr bool can_find = false;

template<typename Owner, typename Parent, typename After, typename Out>
constexpr bool can_find<Owner, Parent, After, Out,
                        std::void_t<decltype(std::declval<Owner &>().find_child(
                            Parent{}, After{}, tag_view{}, std::declval<Out &>()))>> = true;

using N = document_node;
using C = const_document_node;
static_assert(can_find<document, N, N, N> && can_find<document, N, N, C>);
static_assert(can_find<const document, C, N, C> && can_find<const document, N, C, C>);
static_assert(!can_find<document, C, N, N> && !can_find<document, N, C, N>);
static_assert(!can_find<const document, N, N, N>);

// Two roots. The constructed root has two primitive children with the same tag.
constexpr std::uint8_t wire[]{0xe0, 6, 1, 1, 0xaa, 1, 1, 0xbb, 1, 1, 0xcc};
constexpr byte_view input{wire, sizeof(wire)};

opentlv_document_options_t options_for(const opentlv_allocator_t *allocator)
{
    static constexpr auto policy = [](tag_view tag, kind &role) noexcept {
        role = tag.data[0] == 0xe0 ? kind::constructed : kind::primitive;
        return result::ok;
    };
    return {document_test::one_byte,
            to_c(classifier{policy}),
            allocator,
            1,
            8,
            64,
            OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
}

TEST(CppDocument, DistinguishesDisengagedFromEmptyAndCanReuseMovedFromOwner)
{
    document doc;
    const auto options = options_for(nullptr);
    std::uint64_t revision = 42;
    document_node root;
    EXPECT_FALSE(doc);
    EXPECT_EQ(result::invalid_arg, doc.revision(revision));
    EXPECT_EQ(42U, revision);
    EXPECT_EQ(result::invalid_arg, doc.first_child({}, root));

    ASSERT_EQ(result::ok, document::create(options, doc));
    ASSERT_TRUE(doc);
    EXPECT_EQ(result::ok, doc.revision(revision));
    EXPECT_EQ(0U, revision);
    EXPECT_EQ(result::ok, doc.first_child({}, root));
    EXPECT_FALSE(root);

    document moved(std::move(doc));
    ASSERT_TRUE(moved);
    moved = document{};
    EXPECT_FALSE(moved);
    ASSERT_EQ(result::ok, document::parse(options, {}, {}, doc));
    EXPECT_TRUE(doc);
    // A successful parse has installed a fresh tree in the moved-from owner.
    // NOLINTNEXTLINE(clang-analyzer-cplusplus.Move)
    EXPECT_EQ(result::ok, doc.last_child({}, root));
    EXPECT_FALSE(root);
}

void expect_leaf_view(const document &doc, const_document_node node, const element_view &saved,
                      std::uint8_t payload)
{
    element_view current;
    ASSERT_EQ(result::ok, doc.element(node, current));
    ASSERT_EQ(saved.tag.data, current.tag.data);
    ASSERT_EQ(saved.value.data, current.value.data);
    ASSERT_EQ(1U, current.tag.size);
    ASSERT_EQ(1U, current.value.size);
    EXPECT_EQ(1U, saved.tag.data[0]);
    EXPECT_EQ(payload, saved.value.data[0]);
}

TEST(CppDocument, MovesTransferBorrowsAndReleaseEachTreeOnce)
{
    document_test::heap storage, displaced;
    const auto allocator = storage.allocator();
    const auto old_allocator = displaced.allocator();
    const auto options = options_for(&allocator);
    {
        document target;
        frame scratch{};
        ASSERT_EQ(result::ok,
                  document::parse(options_for(&old_allocator), input, {&scratch, 1}, target));
        document_node root;
        const_document_node child;
        element_view before;
        {
            document source;
            ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, source));
            ASSERT_EQ(result::ok, source.first_child({}, root));
            ASSERT_EQ(result::ok, std::as_const(source).first_child(root, child));
            ASSERT_EQ(result::ok, source.element(child, before));

            const auto requests = storage.requests;
            const auto releases = storage.releases;
            document moved(std::move(source));
            // NOLINTNEXTLINE(bugprone-use-after-move)
            EXPECT_FALSE(source);
            expect_leaf_view(moved, child, before, 0xaa);
            target = std::move(moved);
            // NOLINTNEXTLINE(bugprone-use-after-move)
            EXPECT_FALSE(moved);
            EXPECT_TRUE(displaced.live.empty());
            EXPECT_EQ(displaced.requests, displaced.releases);
            document &same = target;
            target = std::move(same);
            EXPECT_EQ(requests, storage.requests);
            EXPECT_EQ(releases, storage.releases);
        }
        // Both moved-from owners have been destroyed. Resume both traversals.
        expect_leaf_view(target, child, before, 0xaa);
        document_node sibling;
        ASSERT_EQ(result::ok, target.next_sibling(root, sibling));
        ASSERT_TRUE(sibling);
        const_document_node parent;
        ASSERT_EQ(result::ok, std::as_const(target).parent(child, parent));
        EXPECT_EQ(root, parent);
        ASSERT_EQ(result::ok, target.next_sibling(child, child));
        ASSERT_TRUE(child);
    }
    EXPECT_TRUE(storage.live.empty());
    EXPECT_EQ(storage.requests, storage.releases);
}

TEST(CppDocument, ReacquiresNodesAfterParsingIdenticalBytesIntoAnEngagedOwner)
{
    document_test::heap first, second;
    const auto a = first.allocator(), b = second.allocator();
    frame scratch{};
    document doc;
    document_node root;
    ASSERT_EQ(result::ok, document::parse(options_for(&a), input, {&scratch, 1}, doc));
    ASSERT_EQ(result::ok, doc.first_child({}, root));
    ASSERT_TRUE(root);
    ASSERT_EQ(result::ok, document::parse(options_for(&b), input, {&scratch, 1}, doc));
    EXPECT_TRUE(first.live.empty());
    EXPECT_EQ(first.requests, first.releases);
    ASSERT_EQ(result::ok, doc.first_child({}, root));
    document_node leaf;
    ASSERT_EQ(result::ok, doc.last_child(root, leaf));
    element_view view;
    ASSERT_EQ(result::ok, doc.element(leaf, view));
    ASSERT_EQ(1U, view.value.size);
    EXPECT_EQ(0xbb, view.value.data[0]);

    ASSERT_EQ(result::ok, document::create(options_for(&a), doc));
    EXPECT_TRUE(second.live.empty());
    EXPECT_EQ(second.requests, second.releases);
    ASSERT_EQ(result::ok, doc.first_child({}, root));
    EXPECT_FALSE(root);
    doc = document{};
    EXPECT_FALSE(doc);
    EXPECT_TRUE(first.live.empty());
    EXPECT_EQ(first.requests, first.releases);
}

TEST(CppDocument, FailedAcquisitionPreservesOwnerNodesAndViews)
{
    document_test::heap storage;
    const auto allocator = storage.allocator();
    const auto options = options_for(&allocator);
    {
        document doc;
        storage.fail_at = storage.requests;
        ASSERT_EQ(result::allocation, document::create(options, doc));
        EXPECT_FALSE(doc);
        frame scratch{};
        ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
        document_node last;
        ASSERT_EQ(result::ok, doc.last_child({}, last));
        element_view before;
        ASSERT_EQ(result::ok, doc.element(last, before));
        const auto live = storage.live;
        storage.fail_at = storage.requests;
        EXPECT_EQ(result::allocation, document::create(options, doc));
        storage.fail_at = storage.requests + 1;
        EXPECT_EQ(result::allocation, document::parse(options, input, {&scratch, 1}, doc));
        EXPECT_EQ(result::truncated,
                  document::parse(options, {wire, sizeof(wire) - 1}, {&scratch, 1}, doc));
        EXPECT_EQ(live, storage.live);
        document_node again;
        ASSERT_EQ(result::ok, doc.last_child({}, again));
        EXPECT_EQ(last, again);
        element_view after;
        ASSERT_EQ(result::ok, doc.element(again, after));
        EXPECT_EQ(before.tag.data, after.tag.data);
        EXPECT_EQ(before.value.data, after.value.data);

        ASSERT_EQ(result::ok, document::create(options, doc));
        EXPECT_EQ(result::ok, doc.last_child({}, again));
        EXPECT_FALSE(again);
        EXPECT_EQ(1U, storage.live.size());
        ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
        ASSERT_EQ(result::ok, doc.last_child({}, again));
        EXPECT_TRUE(again);
    }
    EXPECT_TRUE(storage.live.empty());
    EXPECT_EQ(storage.requests - storage.failures, storage.releases);
}

// Walk the same sibling sequence in the two independently parsed trees.
template<typename Owner, typename Node>
void compare_children(Owner &doc, Node parent, const opentlv_document_t *native,
                      const opentlv_document_node_t *native_parent)
{
    Node node, previous, last;
    const opentlv_document_node_t *current = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_first_child(native, native_parent, &current));
    ASSERT_EQ(result::ok, doc.first_child(parent, node));
    ASSERT_EQ(result::ok, doc.last_child(parent, last));
    while (current) {
        ASSERT_TRUE(node);
        Node ancestor, prev;
        ASSERT_EQ(result::ok, doc.parent(node, ancestor));
        EXPECT_EQ(parent, ancestor);
        ASSERT_EQ(result::ok, doc.prev_sibling(node, prev));
        EXPECT_EQ(previous, prev);

        opentlv_kind_t expected_kind{};
        opentlv_element_t expected{};
        opentlv_document_source_location_t expected_location{}, location{};
        kind role{};
        element_view element;
        ASSERT_EQ(OPENTLV_OK, opentlv_document_kind(native, current, &expected_kind));
        ASSERT_EQ(result::ok, doc.kind(node, role));
        EXPECT_EQ(from_c(expected_kind), role);
        ASSERT_EQ(OPENTLV_OK, opentlv_document_element(native, current, &expected));
        ASSERT_EQ(result::ok, doc.element(node, element));
        ASSERT_EQ(expected.tag.size, element.tag.size);
        EXPECT_TRUE(
            std::equal(expected.tag.data, expected.tag.data + expected.tag.size, element.tag.data));
        ASSERT_EQ(expected.value.size, element.value.size);
        if (expected.value.data) {
            ASSERT_NE(nullptr, element.value.data);
            EXPECT_TRUE(std::equal(expected.value.data, expected.value.data + expected.value.size,
                                   element.value.data));
        } else {
            EXPECT_EQ(nullptr, element.value.data);
        }
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_document_source_location(native, current, &expected_location));
        ASSERT_EQ(result::ok, doc.source_location(node, location));
        EXPECT_EQ(expected_location.offset, location.offset);
        EXPECT_EQ(expected_location.size, location.size);

        Node match;
        const opentlv_document_node_t *native_match = nullptr;
        ASSERT_EQ(OPENTLV_OK, opentlv_document_find_child(native, native_parent, nullptr,
                                                          &expected.tag, &native_match));
        ASSERT_EQ(result::ok, doc.find_child(parent, {}, element.tag, match));
        while (native_match && native_match != current) {
            ASSERT_TRUE(match);
            ASSERT_EQ(OPENTLV_OK, opentlv_document_find_child(native, native_parent, native_match,
                                                              &expected.tag, &native_match));
            ASSERT_EQ(result::ok, doc.find_child(parent, match, element.tag, match));
        }
        ASSERT_EQ(current, native_match);
        EXPECT_EQ(node, match);

        compare_children(doc, node, native, current);
        previous = node;
        ASSERT_EQ(OPENTLV_OK, opentlv_document_next_sibling(native, current, &current));
        ASSERT_EQ(result::ok, doc.next_sibling(node, node));
    }
    EXPECT_FALSE(node);
    EXPECT_EQ(previous, last);
}

TEST(CppDocument, MutableAndConstTraversalMatchCWithoutAllocating)
{
    document_test::heap storage;
    const auto allocator = storage.allocator();
    const auto options = options_for(&allocator);
    frame scratch{};
    document doc;
    ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
    opentlv_document_t *raw = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_parse(&options, wire, sizeof(wire), &scratch, 1, &raw));
    std::unique_ptr<opentlv_document_t, decltype(&opentlv_document_destroy)> native{
        raw, opentlv_document_destroy};

    const auto requests = storage.requests;
    const auto releases = storage.releases;
    compare_children(doc, document_node{}, native.get(), nullptr);
    compare_children(std::as_const(doc), const_document_node{}, native.get(), nullptr);
    EXPECT_EQ(requests, storage.requests);
    EXPECT_EQ(releases, storage.releases);
}

TEST(CppDocument, FailedInPlaceNavigationPreservesMutableAndConstHandles)
{
    const auto options = options_for(nullptr);
    frame scratch{};
    document doc, other;
    ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
    ASSERT_EQ(result::ok, document::create(options, other));
    document_node parent, first;
    ASSERT_EQ(result::ok, doc.first_child({}, parent));
    ASSERT_EQ(result::ok, doc.first_child(parent, first));
    ASSERT_TRUE(first);

    const auto check = [parent](auto &owner, auto &foreign_owner, auto node) {
        const auto saved = node;
        EXPECT_EQ(result::invalid_arg, foreign_owner.next_sibling(node, node));
        ASSERT_EQ(saved, node);
        EXPECT_EQ(result::invalid_tag_size, owner.find_child(parent, node, {}, node));
        EXPECT_EQ(saved, node);
    };
    check(doc, other, first);
    check(std::as_const(doc), std::as_const(other), const_document_node{first});
}

TEST(CppDocument, FailedReadsPreserveOutputsAndLookupExhaustionClearsMatch)
{
    const auto options = options_for(nullptr);
    frame scratch{};
    document doc, other;
    ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
    ASSERT_EQ(result::ok, document::create(options, other));
    document_node root, node;
    ASSERT_EQ(result::ok, doc.first_child({}, root));
    ASSERT_EQ(result::ok, doc.first_child(root, node));
    const auto saved = node;
    EXPECT_EQ(result::invalid_arg, other.first_child(root, node));
    EXPECT_EQ(result::null_arg, doc.next_sibling({}, node));
    const tag_view lookup{wire + 2, 1};
    EXPECT_EQ(result::invalid_arg, doc.find_child({}, node, lookup, node));
    EXPECT_EQ(result::invalid_tag_size, doc.find_child(root, {}, {}, node));
    EXPECT_EQ(saved, node);

    kind role = kind::constructed;
    EXPECT_EQ(result::invalid_arg, other.kind(node, role));
    EXPECT_EQ(kind::constructed, role);
    element_view element{{wire, 1}, {wire + 2, 3}};
    EXPECT_EQ(result::null_arg, doc.element({}, element));
    EXPECT_EQ(wire, element.tag.data);
    EXPECT_EQ(wire + 2, element.value.data);
    opentlv_document_source_location_t location{99, 42};
    EXPECT_EQ(result::invalid_arg, other.source_location(node, location));
    EXPECT_EQ(99U, location.offset);
    EXPECT_EQ(42U, location.size);

    const_document_node match = node;
    ASSERT_EQ(result::ok, doc.find_child(root, match, lookup, match));
    ASSERT_TRUE(match);
    EXPECT_NE(saved, match);
    ASSERT_EQ(result::ok, doc.find_child(root, match, lookup, match));
    EXPECT_FALSE(match);
}

template<std::size_t Size>
void check_encoding(const document &doc, const_document_node node, const opentlv_document_t *native,
                    const opentlv_document_node_t *native_node, fixed_format format,
                    const std::array<std::uint8_t, Size> &expected)
{
    const auto config = to_c(format);
    std::size_t count = SIZE_MAX, native_count = SIZE_MAX;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure(native, native_node, &config, &native_count));
    ASSERT_EQ(result::ok, doc.measure(node, format, count));
    EXPECT_EQ(Size, count);
    EXPECT_EQ(native_count, count);

    frame frames[2]{};
    std::array<std::uint8_t, Size> bytes{}, native_bytes{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_encode(native, native_node, &config, native_bytes.data(),
                                                  Size, frames, 2, &native_count));
    ASSERT_EQ(result::ok, doc.encode(node, format, {bytes.data(), Size}, {frames, 2}, count));
    EXPECT_EQ(Size, count);
    EXPECT_EQ(native_count, count);
    EXPECT_EQ(expected, bytes);
    EXPECT_EQ(native_bytes, bytes);
}

TEST(CppDocument, OrderedEditsAndDestinationEncodingsMatchC)
{
    auto options = options_for(nullptr);
    options.max_depth = 2;
    const auto format = from_c(options.format);
    document doc;
    ASSERT_EQ(result::ok, document::create(options, doc));
    opentlv_document_t *raw = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &raw));
    std::unique_ptr<opentlv_document_t, decltype(&opentlv_document_destroy)> native{
        raw, opentlv_document_destroy};
    check_encoding(doc, {}, raw, nullptr, format, std::array<std::uint8_t, 0>{});

    const element_view leaf{{wire + 2, 1}, {wire + 4, 1}};
    const element_view branch{{wire, 1}, {wire + 2, 3}};
    const auto c_leaf = to_c(leaf), c_branch = to_c(branch);
    document_node tail, root, child, nested;
    const opentlv_document_node_t *c_tail{}, *c_root{}, *c_child{}, *c_nested{};
    ASSERT_EQ(result::ok, doc.insert({}, {}, leaf, &tail));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(raw, nullptr, nullptr, &c_leaf, &c_tail));
    ASSERT_EQ(result::ok, doc.insert_constructed({}, tail, branch, {}, &root));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed(raw, nullptr, c_tail, &c_branch,
                                                              nullptr, 0, &c_root));
    ASSERT_EQ(result::ok, doc.first_child(root, child));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_first_child(raw, c_root, &c_child));

    constexpr std::uint8_t empty_branch[]{0xe0, 0};
    frame scratch{};
    ASSERT_EQ(result::ok, doc.insert_subtree(root, child, {empty_branch, sizeof(empty_branch)},
                                             {&scratch, 1}, &nested));
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_insert_subtree(raw, c_root, c_child, empty_branch,
                                              sizeof(empty_branch), &scratch, 1, &c_nested));
    ASSERT_EQ(result::ok, doc.replace_constructed(nested, branch, {}, &nested));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed(raw, c_nested, &c_branch, nullptr, 0,
                                                               &c_nested));
    const element_view replacement{{wire + 2, 1}, {wire + 7, 1}};
    const auto c_replacement = to_c(replacement);
    ASSERT_EQ(result::ok, doc.replace(child, replacement));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace(raw, c_child, &c_replacement, nullptr));
    const fixed_format wide{{1}, {2, byte_order::little_endian}};
    check_encoding(doc, {}, raw, nullptr, wide,
                   std::array<std::uint8_t, 18>{0xe0, 11, 0, 0xe0, 4, 0, 1, 1, 0, 0xaa, 1, 1, 0,
                                                0xbb, 1, 1, 0, 0xaa});
    check_encoding(doc, nested, raw, c_nested, wide,
                   std::array<std::uint8_t, 7>{0xe0, 4, 0, 1, 1, 0, 0xaa});

    ASSERT_EQ(result::ok, doc.erase(nested));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(raw, c_nested));
    check_encoding(doc, {}, raw, nullptr, format,
                   std::array<std::uint8_t, 8>{0xe0, 3, 1, 1, 0xbb, 1, 1, 0xaa});
    std::uint64_t revision{}, c_revision{};
    ASSERT_EQ(result::ok, doc.revision(revision));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(raw, &c_revision));
    EXPECT_EQ(6U, revision);
    EXPECT_EQ(c_revision, revision);
}

TEST(CppDocument, RejectedEditsPreserveRevisionHandlesViewsAndWire)
{
    document_test::heap storage;
    const auto allocator = storage.allocator();
    const auto options = options_for(&allocator);
    document doc;
    frame scratch{};
    ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
    document_node root, child;
    ASSERT_EQ(result::ok, doc.first_child({}, root));
    ASSERT_EQ(result::ok, doc.first_child(root, child));
    element_view before;
    ASSERT_EQ(result::ok, doc.element(child, before));
    const auto live = storage.live;
    auto out = child;
    const element_view truncated{{wire, 1}, {wire + 2, 5}};
    EXPECT_EQ(result::truncated, doc.replace_constructed(root, truncated, {}, &out));
    EXPECT_EQ(result::truncated, doc.insert_constructed({}, {}, truncated, {}, &out));
    EXPECT_EQ(result::invalid_arg, doc.insert_subtree({}, {}, input, {&scratch, 1}, &out));
    EXPECT_EQ(result::invalid_arg, doc.insert({}, child, before, &out));
    EXPECT_EQ(result::null_arg, doc.erase({}));
    storage.fail_at = storage.requests;
    EXPECT_EQ(result::allocation, doc.replace(child, before, &out));
    EXPECT_EQ(live, storage.live);
    ASSERT_EQ(child, out);
    element_view after;
    ASSERT_EQ(result::ok, doc.element(out, after));
    EXPECT_EQ(before.tag.data, after.tag.data);
    EXPECT_EQ(before.value.data, after.value.data);
    std::uint64_t revision = 1;
    ASSERT_EQ(result::ok, doc.revision(revision));
    EXPECT_EQ(0U, revision);
    std::array<std::uint8_t, sizeof(wire)> bytes{};
    std::size_t written{};
    ASSERT_EQ(result::ok, doc.encode({}, from_c(options.format), {bytes.data(), bytes.size()},
                                     {&scratch, 1}, written));
    ASSERT_EQ(sizeof(wire), written);
    EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), wire));
}

TEST(CppDocument, TraversalResumesAtSurvivingSiblingsAcrossSubtreeEdits)
{
    document_test::heap storage;
    const auto allocator = storage.allocator();
    auto options = options_for(&allocator);
    options.max_depth = 2;
    options.max_nodes = 9;
    frame scratch{};
    document doc;
    ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
    document_node root, left, right;
    ASSERT_EQ(result::ok, doc.first_child({}, root));
    ASSERT_EQ(result::ok, doc.first_child(root, left));
    ASSERT_EQ(result::ok, doc.next_sibling(left, right));
    const_document_node cursor = left;
    element_view left_view, parent_view;
    ASSERT_EQ(result::ok, doc.element(cursor, left_view));
    ASSERT_EQ(result::ok, doc.element(root, parent_view));

    // Insert a two-child subtree between the leaves and step into its new position.
    document_node current;
    ASSERT_EQ(result::ok, doc.insert_subtree(root, right, {wire, 8}, {&scratch, 1}, &current));
    const_document_node next;
    ASSERT_EQ(result::ok, std::as_const(doc).next_sibling(cursor, next));
    EXPECT_EQ(current, next);
    const element_view branch{{wire, 1}, {wire + 2, 6}};
    auto releases = storage.releases;
    ASSERT_EQ(result::ok, doc.replace_constructed(current, branch, {}, &current));
    EXPECT_EQ(releases + 3, storage.releases);
    ASSERT_EQ(result::ok, doc.next_sibling(cursor, next));
    EXPECT_EQ(current, next);
    document_node child;
    ASSERT_EQ(result::ok, doc.last_child(current, child));
    element_view borrowed;
    ASSERT_EQ(result::ok, doc.element(child, borrowed));

    // The replacement copies its input from a descendant that it then releases.
    releases = storage.releases;
    ASSERT_EQ(result::ok, doc.replace(current, borrowed, &current));
    EXPECT_EQ(releases + 3, storage.releases);
    element_view replacement;
    ASSERT_EQ(result::ok, doc.element(current, replacement));
    ASSERT_EQ(1U, replacement.value.size);
    EXPECT_EQ(0xbb, replacement.value.data[0]);
    ASSERT_EQ(result::ok, doc.prev_sibling(right, next));
    EXPECT_EQ(current, next);

    document_node inserted;
    ASSERT_EQ(result::ok, doc.insert_constructed(root, right, branch, {}, &inserted));
    ASSERT_EQ(result::ok, doc.insert(inserted, {}, left_view));
    ASSERT_EQ(result::ok, doc.next_sibling(current, next));
    EXPECT_EQ(inserted, next);
    // Save the successor before erasing the inserted subtree and its three children.
    ASSERT_EQ(result::ok, doc.next_sibling(inserted, next));
    ASSERT_EQ(right, next);
    releases = storage.releases;
    ASSERT_EQ(result::ok, doc.erase(inserted));
    EXPECT_EQ(releases + 4, storage.releases);
    const_document_node previous;
    ASSERT_EQ(result::ok, std::as_const(doc).prev_sibling(next, previous));
    EXPECT_EQ(current, previous);
    expect_leaf_view(doc, previous, replacement, 0xbb);
    ASSERT_EQ(result::ok, doc.erase(current));
    ASSERT_EQ(result::ok, std::as_const(doc).prev_sibling(next, previous));
    EXPECT_EQ(cursor, previous);
    ASSERT_EQ(result::ok, doc.parent(next, previous));
    EXPECT_EQ(root, previous);
    element_view after;
    ASSERT_EQ(result::ok, doc.element(root, after));
    ASSERT_EQ(parent_view.tag.data, after.tag.data);
    EXPECT_EQ(0xe0, parent_view.tag.data[0]);
    expect_leaf_view(doc, cursor, left_view, 0xaa);
}

TEST(CppDocument, EachFailedAllocationPreservesTheTreeAndBorrowedBytes)
{
    document_test::heap storage;
    const auto allocator = storage.allocator();
    const auto options = options_for(&allocator);
    frame scratch{};
    {
        document doc;
        ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
        document_node root, child;
        ASSERT_EQ(result::ok, doc.first_child({}, root));
        ASSERT_EQ(result::ok, doc.first_child(root, child));
        element_view view;
        ASSERT_EQ(result::ok, doc.element(child, view));
        const auto live = storage.live;
        document_node out = child;
        const auto fail_each = [&](const char *name, std::size_t allocations, const auto &call) {
            SCOPED_TRACE(name);
            for (std::size_t i = 0; i < allocations; ++i) {
                SCOPED_TRACE(i);
                storage.fail_at = storage.requests + i;
                ASSERT_EQ(result::allocation, call());
                ASSERT_EQ(live, storage.live);
                ASSERT_EQ(child, out);
                const_document_node again;
                ASSERT_EQ(result::ok, std::as_const(doc).first_child(root, again));
                ASSERT_EQ(child, again);
                expect_leaf_view(doc, again, view, 0xaa);
                std::uint64_t revision = 1;
                ASSERT_EQ(result::ok, doc.revision(revision));
                EXPECT_EQ(0U, revision);
                std::array<std::uint8_t, sizeof(wire)> bytes{};
                std::size_t count{};
                ASSERT_EQ(result::ok,
                          doc.encode({}, from_c(options.format), {bytes.data(), bytes.size()},
                                     {&scratch, 1}, count));
                ASSERT_EQ(sizeof(wire), count);
                EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), wire));
            }
        };
        // One allocation per document record or node. The wire edits stage three nodes.
        const element_view branch{{wire, 1}, {wire + 2, 6}};
        ASSERT_NO_FATAL_FAILURE(
            fail_each("create", 1, [&] { return document::create(options, doc); }));
        ASSERT_NO_FATAL_FAILURE(fail_each(
            "parse", 5, [&] { return document::parse(options, input, {&scratch, 1}, doc); }));
        ASSERT_NO_FATAL_FAILURE(
            fail_each("insert", 1, [&] { return doc.insert({}, root, view, &out); }));
        ASSERT_NO_FATAL_FAILURE(
            fail_each("replace", 1, [&] { return doc.replace(root, view, &out); }));
        ASSERT_NO_FATAL_FAILURE(fail_each("insert_constructed", 3, [&] {
            return doc.insert_constructed({}, root, branch, {}, &out);
        }));
        ASSERT_NO_FATAL_FAILURE(fail_each("replace_constructed", 3, [&] {
            return doc.replace_constructed(root, branch, {}, &out);
        }));
        ASSERT_NO_FATAL_FAILURE(fail_each("insert_subtree", 3, [&] {
            return doc.insert_subtree({}, root, {wire, 8}, {&scratch, 1}, &out);
        }));
    }
    EXPECT_TRUE(storage.live.empty());
    EXPECT_EQ(storage.requests - storage.failures, storage.releases);
}

TEST(CppDocument, EncodeReportsRequiredCapacityAndPreservesOutputOnFailure)
{
    const auto options = options_for(nullptr);
    const auto format = from_c(options.format);
    frame scratch{};
    document doc;
    std::array<std::uint8_t, sizeof(wire)> bytes;
    bytes.fill(0x5a);
    const auto untouched = bytes;
    const mutable_byte_view output{bytes.data(), bytes.size()};
    std::size_t count = 42;
    EXPECT_EQ(result::invalid_arg, doc.measure({}, format, count));
    EXPECT_EQ(result::invalid_arg, doc.encode({}, format, output, {}, count));
    EXPECT_EQ(42U, count);
    ASSERT_EQ(result::ok, document::parse(options, input, {&scratch, 1}, doc));
    const_document_node last;
    ASSERT_EQ(result::ok, std::as_const(doc).last_child({}, last));
    element_view saved;
    ASSERT_EQ(result::ok, doc.element(last, saved));
    const fixed_format wrong_tag{{2}, format.length};
    EXPECT_EQ(result::invalid_tag_size, doc.measure({}, wrong_tag, count));
    EXPECT_EQ(result::invalid_tag_size, doc.encode({}, wrong_tag, output, {&scratch, 1}, count));
    EXPECT_EQ(result::depth, doc.encode({}, format, output, {}, count));
    EXPECT_EQ(42U, count);
    EXPECT_EQ(result::buffer_too_short,
              doc.encode({}, format, {bytes.data(), bytes.size() - 1}, {&scratch, 1}, count));
    ASSERT_EQ(sizeof(wire), count);
    EXPECT_EQ(untouched, bytes);
    ASSERT_EQ(result::ok, doc.encode({}, format, {bytes.data(), count}, {&scratch, 1}, count));
    EXPECT_EQ(sizeof(wire), count);
    EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), wire));
    ASSERT_EQ(result::ok, doc.measure(last, format, count));
    EXPECT_EQ(3U, count);
    expect_leaf_view(doc, last, saved, 0xcc);
    std::uint64_t revision = 1;
    ASSERT_EQ(result::ok, doc.revision(revision));
    EXPECT_EQ(0U, revision);
}

} // namespace
