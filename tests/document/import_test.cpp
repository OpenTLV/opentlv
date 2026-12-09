#include "accounting.hpp"
#include "fixture.h"
#include "heap.hpp"

#include <opentlv/document/document.h>
#include <opentlv/document/import.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

using bytes = std::vector<uint8_t>;
using document_test::expect_accounting;
using document_test::heap;

// Tags 20 to 2F are constructed and F0 to F2 make the classifier misbehave.
// Every other tag is primitive.
constexpr uint8_t rejected = 0xF0;     // The classifier returns OPENTLV_ERR_NESTING.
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
        *kind = (tag->data[0] & 0xF0) == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
        return OPENTLV_OK;
    }
}

constexpr opentlv_fixed_format_t one_byte = document_test::one_byte;
// One tag byte and a two-byte length, for deep chains.
constexpr opentlv_fixed_format_t two_byte{{1}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
// One tag byte and an eight-byte length, for sizes near SIZE_MAX.
constexpr opentlv_fixed_format_t widest{{1}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};

// Root 20 holds 01 = AA and an empty 21, and root 02 is empty.
const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

struct limits {
    size_t depth = SIZE_MAX;
    size_t nodes = SIZE_MAX;
    size_t size = SIZE_MAX;
};

// A document output that a failed call must leave unchanged. It is never
// dereferenced.
opentlv_document_t *unchanged_document()
{
    static int marker;
    return reinterpret_cast<opentlv_document_t *>(&marker);
}

opentlv_document_builder_t *unchanged_builder()
{
    static int marker;
    return reinterpret_cast<opentlv_document_builder_t *>(&marker);
}

std::string hex(const uint8_t *data, size_t size)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < size; ++i) {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 0x0F];
    }
    return out;
}

const opentlv_document_node_t *first(const opentlv_document_t *document,
                                     const opentlv_document_node_t *parent)
{
    const opentlv_document_node_t *child = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, parent, &child));
    return child;
}

const opentlv_document_node_t *next(const opentlv_document_t *document,
                                    const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *sibling = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &sibling));
    return sibling;
}

const opentlv_document_node_t *parent_of(const opentlv_document_t *document,
                                         const opentlv_document_node_t *node)
{
    const opentlv_document_node_t *parent = nullptr;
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

// The tree in wire order through the public reads: a primitive is
// tag=payload and a constructed node lists its children in brackets, so the
// documented input is "20[01=AA 21[]] 02=". The walk does not recurse.
std::string describe(const opentlv_document_t *document)
{
    std::string out;
    bool separate = false;
    for (auto node = first(document, nullptr); node;) {
        out += separate ? " " : "";
        const auto element = view(document, node);
        out += hex(element.tag.data, element.tag.size);
        if (kind_of(document, node) == OPENTLV_KIND_CONSTRUCTED) {
            out += '[';
            separate = false;
            if (const auto child = first(document, node)) {
                node = child;
                continue;
            }
            out += ']';
        } else {
            out += '=' + hex(element.value.data, static_cast<size_t>(element.value.size));
        }
        separate = true;
        // Close each ancestor whose children are done, up to one with a sibling.
        auto sibling = next(document, node);
        while (!sibling && (node = parent_of(document, node)) != nullptr) {
            out += ']';
            sibling = next(document, node);
        }
        node = sibling;
    }
    return out;
}

uint64_t revision_of(const opentlv_document_t *document)
{
    uint64_t revision = UINT64_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &revision));
    return revision;
}

// A caller's allocator, a counting classifier and the options that use them.
// When the test ends, every block must have been released exactly once.
struct context {
    context() = default;
    context(const context &) = delete;
    context &operator=(const context &) = delete;

    ~context()
    {
        EXPECT_TRUE(storage.live.empty());
        EXPECT_EQ(storage.requests - storage.failures, storage.releases);
    }

    opentlv_document_options_t options(const opentlv_fixed_format_t &format = one_byte,
                                       const limits &limit = {}, uint32_t flags = 0)
    {
        return {format, {classify, &classified}, &allocator, limit.depth, limit.nodes, limit.size,
                flags};
    }

    heap storage;
    opentlv_allocator_t allocator = storage.allocator();
    size_t classified = 0;
};

// Parse input with a workspace of capacity frames. Null pointers stand for an
// empty input and an empty workspace.
opentlv_result_t parse(const opentlv_document_options_t &options, const bytes &input,
                       size_t capacity, opentlv_document_t **document)
{
    std::vector<opentlv_frame_t> frames(capacity);
    return opentlv_document_parse(&options, input.empty() ? nullptr : input.data(), input.size(),
                                  frames.empty() ? nullptr : frames.data(), capacity, document);
}

// Expect a parse to fail with result, publishing nothing and releasing every
// block it allocated. calls is how often it may call the classifier.
void expect_parse_error(opentlv_result_t result, const bytes &input, size_t capacity,
                        const opentlv_fixed_format_t &format, const limits &limit, size_t calls)
{
    context c;
    const auto options = c.options(format, limit);
    opentlv_document_t *document = unchanged_document();
    EXPECT_EQ(result, parse(options, input, capacity, &document));
    EXPECT_EQ(unchanged_document(), document);
    EXPECT_TRUE(c.storage.live.empty());
    EXPECT_EQ(calls, c.classified);
}

// Events whose tag and payload borrow the given bytes, which must outlive
// each call that receives them.
opentlv_event_t begin(const bytes &tag)
{
    return {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{tag.data(), tag.size()}, {nullptr, 0}}};
}

opentlv_event_t element(const bytes &tag, const bytes &payload = {})
{
    return {
        OPENTLV_EVENT_KIND_ELEMENT,
        0,
        0,
        {{tag.data(), tag.size()}, {payload.empty() ? nullptr : payload.data(), payload.size()}}};
}

opentlv_event_t end()
{
    return {OPENTLV_EVENT_KIND_END, 0, 0, {{nullptr, 0}, {nullptr, 0}}};
}

const bytes t01{0x01}, t02{0x02}, t20{0x20}, t21{0x21}, aa{0xAA};

// The events of the documented input.
std::vector<opentlv_event_t> documented_events()
{
    return {begin(t20), element(t01, aa), begin(t21), end(), end(), element(t02)};
}

// A builder whose allocator checks every block when the test ends.
struct build {
    explicit build(const opentlv_fixed_format_t &format = one_byte, const limits &limit = {},
                   uint32_t flags = 0)
    {
        const auto options = c.options(format, limit, flags);
        EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
    }

    ~build()
    {
        opentlv_document_builder_destroy(builder);
        opentlv_document_destroy(published);
    }

    build(const build &) = delete;
    build &operator=(const build &) = delete;

    opentlv_result_t add(const opentlv_event_t &event)
    {
        return opentlv_document_builder_add(builder, &event);
    }

    opentlv_document_t *unfinished() const { return fixture_builder_document(builder); }
    const opentlv_document_node_t *open() const { return fixture_builder_open(builder); }

    opentlv_document_t *finish()
    {
        EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &published));
        return published;
    }

    context c;
    opentlv_document_builder_t *builder = nullptr;
    opentlv_document_t *published = nullptr;
};

// Everything that a failed add or edit must preserve.
struct document_state {
    std::string tree;
    size_t nodes, size;
    uint64_t revision;
    const opentlv_document_node_t *open;
    std::map<const void *, size_t> live;

    bool operator==(const document_state &other) const
    {
        return tree == other.tree && nodes == other.nodes && size == other.size &&
               revision == other.revision && open == other.open && live == other.live;
    }
};

document_state take(const opentlv_document_t *document, const context &c,
                    const opentlv_document_node_t *open = nullptr)
{
    fixture_document_t state{};
    fixture_inspect_document(document, &state);
    return {describe(document), state.nodes, state.size, state.revision, open, c.storage.live};
}

document_state take(const build &b)
{
    return take(b.unfinished(), b.c, b.open());
}

// Expect an add to fail with result and change nothing. calls is how often
// it may call the classifier, and requests how often the allocator.
void expect_add_error(build &b, opentlv_result_t result, const opentlv_event_t &event, size_t calls,
                      size_t requests = 0)
{
    const auto before = take(b);
    const auto requested = b.c.storage.requests;
    const auto classified = b.c.classified;
    EXPECT_EQ(result, b.add(event));
    EXPECT_TRUE(before == take(b));
    EXPECT_EQ(requested + requests, b.c.storage.requests);
    EXPECT_EQ(classified + calls, b.c.classified);
}

TEST(DocumentParse, ParsesTheDocumentedExampleInWireOrder)
{
    context c;
    const auto options = c.options(one_byte, {2, 64, 255});
    bytes input = documented;
    std::vector<opentlv_frame_t> frames(2);
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_parse(&options, input.data(), input.size(),
                                                 frames.data(), frames.size(), &document));
    EXPECT_EQ("20[01=AA 21[]] 02=", describe(document));
    // The classifier sees each element once, and only the record and the
    // four nodes are allocated.
    EXPECT_EQ(4U, c.classified);
    EXPECT_EQ(5U, c.storage.requests);
    EXPECT_EQ(5U, c.storage.live.size());
    EXPECT_EQ(0U, revision_of(document));
    expect_accounting(document);

    // No node points into the input, which may change once the call returns.
    for (auto node = first(document, nullptr); node; node = next(document, node)) {
        const auto element = view(document, node);
        EXPECT_FALSE(element.tag.data >= input.data() && element.tag.data < input.data() + 9);
    }
    std::fill(input.begin(), input.end(), 0xEE);
    std::fill(frames.begin(), frames.end(), opentlv_frame_t{SIZE_MAX, SIZE_MAX});
    EXPECT_EQ("20[01=AA 21[]] 02=", describe(document));
    const auto root = first(document, nullptr);
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind_of(document, root));
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(document, first(document, root)));
    EXPECT_EQ(nullptr, view(document, root).value.data);

    // The parsed document is edited like any other.
    const uint8_t tag = 0x03;
    const opentlv_element_t added{{&tag, 1}, {nullptr, 0}};
    EXPECT_EQ(OPENTLV_OK, opentlv_document_insert(document, nullptr, nullptr, &added, nullptr));
    EXPECT_EQ(1U, revision_of(document));
    opentlv_document_destroy(document);
}

TEST(DocumentParse, ParsesEmptyInputWithoutAWorkspaceEvenWithZeroLimits)
{
    context c;
    const auto options = c.options(one_byte, {0, 0, 0});
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_parse(&options, nullptr, 0, nullptr, 0, &document));
    EXPECT_EQ("", describe(document));
    EXPECT_EQ(0U, revision_of(document));
    EXPECT_EQ(0U, c.classified);
    EXPECT_EQ(1U, c.storage.requests);
    opentlv_document_destroy(document);

    // An empty input may have a pointer, and the workspace may go unused.
    const uint8_t unread = 0xEE;
    opentlv_frame_t frame{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_parse(&options, &unread, 0, &frame, 1, &document));
    EXPECT_EQ("", describe(document));
    opentlv_document_destroy(document);
}

TEST(DocumentParse, KeepsRootsChildrenAndDuplicateTagsInWireOrder)
{
    context c;
    const auto options = c.options();
    opentlv_document_t *document = nullptr;
    const bytes input{0x01, 0x01, 0xAA, 0x20, 0x07, 0x01, 0x00, 0x01,
                      0x01, 0xBB, 0x22, 0x00, 0x01, 0x01, 0xCC};
    ASSERT_EQ(OPENTLV_OK, parse(options, input, 2, &document));
    EXPECT_EQ("01=AA 20[01= 01=BB 22[]] 01=CC", describe(document));
    expect_accounting(document);
    opentlv_document_destroy(document);

    // A primitive payload stays opaque, even when it looks like elements.
    ASSERT_EQ(OPENTLV_OK, parse(options, {0x01, 0x04, 0x20, 0x02, 0x02, 0x00}, 0, &document));
    EXPECT_EQ("01=20020200", describe(document));
    opentlv_document_destroy(document);

    // Wider tags and lengths in little-endian order.
    const auto little = c.options({{2}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}});
    ASSERT_EQ(
        OPENTLV_OK,
        parse(little, {0x20, 0x00, 0x06, 0x00, 0x01, 0x02, 0x02, 0x00, 0xAB, 0xCD}, 1, &document));
    EXPECT_EQ("2000[0102=ABCD]", describe(document));
    expect_accounting(document);
    opentlv_document_destroy(document);
}

TEST(DocumentParse, RejectsArgumentsInTheDocumentedOrderWithoutAllocating)
{
    context c;
    const auto options = c.options();
    const uint8_t input[] = {0x01, 0x00};
    opentlv_frame_t frame{};
    opentlv_document_t *document = unchanged_document();
    const auto rejects = [&](opentlv_result_t result, const opentlv_document_options_t *with,
                             const uint8_t *data, size_t size, opentlv_frame_t *frames,
                             size_t capacity) {
        EXPECT_EQ(result, opentlv_document_parse(with, data, size, frames, capacity, &document));
        EXPECT_EQ(unchanged_document(), document);
    };
    rejects(OPENTLV_ERR_NULL_ARG, nullptr, input, 2, &frame, 1);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_parse(&options, input, 2, &frame, 1, nullptr));
    rejects(OPENTLV_ERR_NULL_ARG, &options, nullptr, 2, &frame, 1);
    rejects(OPENTLV_ERR_NULL_ARG, &options, input, 2, nullptr, 1);
    auto missing = options;
    missing.classifier.classify = nullptr;
    rejects(OPENTLV_ERR_NULL_ARG, &missing, input, 2, &frame, 1);
    opentlv_allocator_t incomplete{heap::allocate, nullptr, &c.storage};
    missing = options;
    missing.allocator = &incomplete;
    rejects(OPENTLV_ERR_NULL_ARG, &missing, input, 2, &frame, 1);
    incomplete = {nullptr, heap::release, &c.storage};
    rejects(OPENTLV_ERR_NULL_ARG, &missing, input, 2, &frame, 1);

    // Missing arguments precede the format, and the format the allocation.
    auto invalid = options;
    invalid.format.identifier.size = 0;
    rejects(OPENTLV_ERR_NULL_ARG, &invalid, nullptr, 2, &frame, 1);
    rejects(OPENTLV_ERR_INVALID_ARG, &invalid, input, 2, &frame, 1);
    auto overflowing = options;
    overflowing.format = {{SIZE_MAX - 7}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    rejects(OPENTLV_ERR_OVERFLOW, &overflowing, input, 2, &frame, 1);
    EXPECT_EQ(0U, c.storage.requests);

    // The record is allocated before any input is read.
    c.storage.fail_at = 0;
    rejects(OPENTLV_ERR_ALLOCATION, &options, input, 2, &frame, 1);
    EXPECT_EQ(1U, c.storage.requests);
    EXPECT_EQ(0U, c.classified);
}

TEST(DocumentParse, PublishesNothingForMalformedInputAndReleasesEveryBlock)
{
    struct failure {
        const char *name;
        bytes input;
        size_t capacity;
        limits limit;
        opentlv_result_t result;
        size_t calls; // Elements classified before the parse stops.
    };
    const failure failures[] = {
        // Root 02 is complete, but root 20 declares five bytes and three follow.
        {"truncated root",
         {0x02, 0x00, 0x20, 0x05, 0x01, 0x01, 0xAA},
         2,
         {},
         OPENTLV_ERR_TRUNCATED,
         1},
        {"header cut after the tag", {0x02}, 2, {}, OPENTLV_ERR_TRUNCATED, 0},
        // Child 01 declares two bytes, but its parent holds one more.
        {"child beyond its parent",
         {0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB},
         2,
         {},
         OPENTLV_ERR_NESTING,
         1},
        {"classifier error",
         {0x01, 0x00, 0x20, 0x02, rejected, 0x00},
         2,
         {},
         OPENTLV_ERR_NESTING,
         3},
        {"classifier end", {0x20, 0x02, ends, 0x00}, 2, {}, OPENTLV_ERR_INVALID_ARG, 2},
        {"no kind", {unclassified, 0x00}, 2, {}, OPENTLV_ERR_INVALID_ARG, 1},
        // Constructed 20, 21 and 22 at depths 0, 1 and 2.
        {"workspace depth", {0x20, 0x04, 0x21, 0x02, 0x22, 0x00}, 2, {}, OPENTLV_ERR_DEPTH, 3},
        {"max_depth",
         {0x20, 0x04, 0x21, 0x02, 0x22, 0x00},
         3,
         {2, SIZE_MAX, SIZE_MAX},
         OPENTLV_ERR_DEPTH,
         3},
        {"flat input without frames", {0x01, 0x00, 0x20, 0x00}, 0, {}, OPENTLV_ERR_DEPTH, 2},
        {"node limit", documented, 2, {SIZE_MAX, 3, SIZE_MAX}, OPENTLV_ERR_LIMIT, 4},
        // 20 and 01 = AA end at byte 5, and 21 at byte 7.
        {"size limit", documented, 2, {SIZE_MAX, SIZE_MAX, 6}, OPENTLV_ERR_LIMIT, 3},
        // Depth precedes the node limit of the same element.
        {"depth before limits",
         {0x20, 0x02, 0x21, 0x00},
         2,
         {1, 1, SIZE_MAX},
         OPENTLV_ERR_DEPTH,
         2},
    };
    for (const auto &expected : failures) {
        SCOPED_TRACE(expected.name);
        expect_parse_error(expected.result, expected.input, expected.capacity, one_byte,
                           expected.limit, expected.calls);
    }
}

TEST(DocumentParse, FailsEachAllocationOnceAndThenPublishesTheDocument)
{
    // The record is request 0 and the node of element k is request k + 1.
    for (size_t point = 0;; ++point) {
        SCOPED_TRACE(point);
        context c;
        c.storage.fail_at = point;
        const auto options = c.options();
        opentlv_document_t *document = unchanged_document();
        const auto result = parse(options, documented, 2, &document);
        if (result == OPENTLV_OK) {
            EXPECT_EQ(5U, point);
            EXPECT_EQ(5U, c.storage.requests);
            EXPECT_EQ("20[01=AA 21[]] 02=", describe(document));
            opentlv_document_destroy(document);
            break;
        }
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION, result);
        EXPECT_EQ(unchanged_document(), document);
        EXPECT_EQ(point + 1, c.storage.requests);
        EXPECT_TRUE(c.storage.live.empty());
        // The refused element was classified, and nothing after it.
        EXPECT_EQ(point, c.classified);
        ASSERT_LT(point, 5U);
    }
}

TEST(DocumentParse, ParsesAThousandLevelsWithoutRecursion)
{
    constexpr size_t levels = 1000;
    // Constructed nodes alternate 20 and 21 around the primitive 01.
    bytes input;
    for (size_t i = 0; i < levels; ++i) {
        const size_t length = 3 * (levels - i);
        input.insert(input.end(),
                     {static_cast<uint8_t>(0x20 | (i & 1)), static_cast<uint8_t>(length >> 8),
                      static_cast<uint8_t>(length)});
    }
    input.insert(input.end(), {0x01, 0x00, 0x00});

    context c;
    const auto options = c.options(two_byte, {levels, SIZE_MAX, SIZE_MAX});
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, input, levels, &document));
    auto node = first(document, nullptr);
    for (size_t i = 1; i < levels; ++i) {
        node = first(document, node);
    }
    const auto leaf = first(document, node);
    ASSERT_NE(nullptr, leaf);
    EXPECT_EQ(OPENTLV_KIND_PRIMITIVE, kind_of(document, leaf));
    EXPECT_EQ(nullptr, first(document, leaf));
    EXPECT_EQ(levels + 1, c.classified);
    expect_accounting(document);
    opentlv_document_destroy(document);

    // One frame or one level fewer stops at the deepest constructed element.
    expect_parse_error(OPENTLV_ERR_DEPTH, input, levels - 1, two_byte, {levels, SIZE_MAX, SIZE_MAX},
                       levels);
    expect_parse_error(OPENTLV_ERR_DEPTH, input, levels, two_byte, {levels - 1, SIZE_MAX, SIZE_MAX},
                       levels);
}

TEST(DocumentBuilderCreate, ValidatesLikeDocumentCreateAndLeavesNothingOnFailure)
{
    context c;
    const auto options = c.options();
    opentlv_document_builder_t *builder = unchanged_builder();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_create(nullptr, &builder));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_create(&options, nullptr));
    auto invalid = options;
    invalid.classifier.classify = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_create(&invalid, &builder));
    invalid = options;
    invalid.format.length.size = 9;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_create(&invalid, &builder));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_create(&invalid, nullptr));
    EXPECT_EQ(0U, c.storage.requests);

    // A refused document record or builder record leaves no block.
    for (size_t point = 0; point < 2; ++point) {
        c.storage.fail_at = c.storage.requests + point;
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION, opentlv_document_builder_create(&options, &builder));
        EXPECT_TRUE(c.storage.live.empty());
    }
    EXPECT_EQ(unchanged_builder(), builder);
    EXPECT_EQ(3U, c.storage.requests);
    c.storage.fail_at = SIZE_MAX;

    // Creation never classifies, and the options may expire afterwards.
    auto expiring = options;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create(&expiring, &builder));
    expiring = {};
    EXPECT_EQ(0U, c.classified);
    const bytes tag{0x01};
    const auto added = element(tag);
    EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &added));
    EXPECT_EQ(1U, c.classified);
    opentlv_document_t *document = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &document));
    EXPECT_EQ("01=", describe(document));
    opentlv_document_builder_destroy(builder);
    opentlv_document_destroy(document);
}

TEST(DocumentBuilder, BuildsTheDocumentedTreeAndIgnoresTheReaderOutputs)
{
    build b(one_byte, {2, SIZE_MAX, SIZE_MAX});
    const uint8_t stray = 0x7E;
    auto events = documented_events();
    for (auto &event : events) {
        event.depth = 99;
        event.offset = 1234;
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            event.element.value = {nullptr, 77};
        } else if (event.kind == OPENTLV_EVENT_KIND_END) {
            event.element = {{&stray, 5}, {nullptr, 3}};
        }
    }
    // The tag of the innermost open node after each event, or 0 for none.
    const uint8_t open[] = {0x20, 0x20, 0x21, 0x20, 0, 0};
    for (size_t i = 0; i < events.size(); ++i) {
        SCOPED_TRACE(i);
        ASSERT_EQ(OPENTLV_OK, b.add(events[i]));
        const auto node = b.open();
        EXPECT_EQ(open[i], node ? view(b.unfinished(), node).tag.data[0] : 0);
    }
    EXPECT_EQ(4U, b.c.classified);
    expect_accounting(b.unfinished());
    const auto unfinished = b.unfinished();
    const auto document = b.finish();
    EXPECT_EQ(unfinished, document);
    EXPECT_EQ("20[01=AA 21[]] 02=", describe(document));
    EXPECT_EQ(0U, revision_of(document));
    EXPECT_EQ(4U, b.c.classified);
}

TEST(DocumentBuilder, CopiesEachEventsBytesBeforeReturning)
{
    build b;
    bytes tag{0x01}, payload{1, 2, 3};
    ASSERT_EQ(OPENTLV_OK, b.add(element(tag, payload)));
    tag[0] = 0x02;
    std::fill(payload.begin(), payload.end(), 0xEE);
    // Bytes borrowed from another node of the same document are copied too.
    const auto source = view(b.unfinished(), first(b.unfinished(), nullptr));
    const opentlv_event_t borrowed{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, source};
    ASSERT_EQ(OPENTLV_OK, b.add(borrowed));
    EXPECT_EQ("01=010203 01=010203", describe(b.finish()));
}

TEST(DocumentBuilder, RejectsEventsInTheDocumentedOrderWithoutChanges)
{
    const bytes wide{0x01, 0x02}, too_long(256, 0xEE), large(254, 0xEE);
    const bytes misbehaving[] = {{rejected}, {ends}, {unclassified}};
    const uint8_t loose = 0x01;
    opentlv_event_t unknown = element(t01);
    unknown.kind = static_cast<opentlv_event_kind_t>(0);
    struct failure {
        const char *name;
        opentlv_event_t added;
        opentlv_result_t result;
        size_t calls;
    };
    const failure failures[] = {
        {"unknown kind", unknown, OPENTLV_ERR_INVALID_ARG, 0},
        {"null tag",
         {OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{nullptr, 1}, {nullptr, 0}}},
         OPENTLV_ERR_NULL_ARG,
         0},
        {"wide tag", element(wide), OPENTLV_ERR_INVALID_TAG_SIZE, 0},
        {"wide BEGIN tag", begin(wide), OPENTLV_ERR_INVALID_TAG_SIZE, 0},
        {"null payload",
         {OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{&loose, 1}, {nullptr, 1}}},
         OPENTLV_ERR_NULL_ARG,
         0},
        {"payload beyond the length field", element(t01, too_long), OPENTLV_ERR_INVALID_LENGTH, 0},
        {"rejected tag", element(misbehaving[0]), OPENTLV_ERR_NESTING, 1},
        {"classifier end", element(misbehaving[1]), OPENTLV_ERR_INVALID_ARG, 1},
        {"no kind", begin(misbehaving[2]), OPENTLV_ERR_INVALID_ARG, 1},
        {"primitive BEGIN", begin(t01), OPENTLV_ERR_INVALID_ARG, 1},
        // An empty payload does not make a constructed tag an ELEMENT.
        {"constructed ELEMENT", element(t21), OPENTLV_ERR_INVALID_ARG, 1},
        {"BEGIN at max_depth", begin(t21), OPENTLV_ERR_DEPTH, 1},
        // 254 payload bytes need 256 bytes in the open root's one-byte length.
        {"open root beyond the length field", element(t01, large), OPENTLV_ERR_INVALID_LENGTH, 1},
    };
    for (const auto &expected : failures) {
        SCOPED_TRACE(expected.name);
        // One open root at max_depth 1, so a nested BEGIN exceeds the depth.
        build b(one_byte, {1, SIZE_MAX, SIZE_MAX});
        ASSERT_EQ(OPENTLV_OK, b.add(begin(t20)));
        ASSERT_EQ(OPENTLV_OK, b.add(element(t01, aa)));
        expect_add_error(b, expected.result, expected.added, expected.calls);
        // The builder stays usable after a failure.
        EXPECT_EQ(OPENTLV_OK, b.add(end()));
        EXPECT_EQ("20[01=AA]", describe(b.finish()));
    }

    // Null arguments, and an END with nothing open, which never classifies.
    build b;
    const auto added = element(t01);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_add(nullptr, &added));
    expect_add_error(b, OPENTLV_ERR_INVALID_ARG, end(), 0);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_add(b.builder, nullptr));
    EXPECT_EQ(0U, b.c.classified);
}

TEST(DocumentBuilder, KeepsTheOpenRootWithinTheLengthFieldAndSIZE_MAX)
{
    // The open root holds 200 payload bytes, so 60 more do not fit its length.
    build b;
    const bytes two_hundred(200, 0xAA), sixty(60, 0xBB), fifty(50, 0xCC);
    ASSERT_EQ(OPENTLV_OK, b.add(begin(t20)));
    ASSERT_EQ(OPENTLV_OK, b.add(element(t01, two_hundred)));
    expect_add_error(b, OPENTLV_ERR_INVALID_LENGTH, element(t02, sixty), 1);
    // A nested element counts toward the outermost length too.
    ASSERT_EQ(OPENTLV_OK, b.add(begin(t21)));
    expect_add_error(b, OPENTLV_ERR_INVALID_LENGTH, element(t02, fifty), 1);
    ASSERT_EQ(OPENTLV_OK, b.add(element(t02, bytes(49, 0xCC))));
    ASSERT_EQ(OPENTLV_OK, b.add(end()));
    ASSERT_EQ(OPENTLV_OK, b.add(end()));
    expect_accounting(b.unfinished());

    // An eight-byte length leaves only size_t to bound the open root.
    build huge(widest);
    ASSERT_EQ(OPENTLV_OK, huge.add(begin(t20)));
    // 9 header bytes plus the value make the root's encoding SIZE_MAX - 10.
    fixture_grow(huge.unfinished(), huge.open(), SIZE_MAX - 19);
    // A 10-byte child makes the root's encoding exactly SIZE_MAX.
    ASSERT_EQ(OPENTLV_OK, huge.add(element(t01, {1})));
    expect_add_error(huge, OPENTLV_ERR_OVERFLOW, element(t02), 1);
}

TEST(DocumentBuilder, LimitsTheLiveNodesAndTheEncodedSize)
{
    {
        build b(one_byte, {SIZE_MAX, 2, SIZE_MAX});
        ASSERT_EQ(OPENTLV_OK, b.add(begin(t20)));
        ASSERT_EQ(OPENTLV_OK, b.add(element(t01)));
        // The limit precedes the allocation, and an END needs no node.
        expect_add_error(b, OPENTLV_ERR_LIMIT, element(t02), 1);
        EXPECT_EQ(OPENTLV_OK, b.add(end()));
    }
    {
        // An element larger than max_size, then one past the remaining room.
        build b(one_byte, {SIZE_MAX, SIZE_MAX, 4});
        expect_add_error(b, OPENTLV_ERR_LIMIT, element(t01, {1, 2, 3}), 1);
        ASSERT_EQ(OPENTLV_OK, b.add(element(t01)));
        expect_add_error(b, OPENTLV_ERR_LIMIT, element(t02, {1}), 1);
        ASSERT_EQ(OPENTLV_OK, b.add(element(t02)));
        EXPECT_EQ("01= 02=", describe(b.finish()));
    }
    // Only an open root's encoding overflows. An encoding longer than
    // SIZE_MAX exceeds every max_size, so a root past it reaches the limit.
    build huge(widest);
    ASSERT_EQ(OPENTLV_OK, huge.add(begin(t20)));
    // 9 header bytes plus the value make the closed root's encoding SIZE_MAX - 9.
    fixture_grow(huge.unfinished(), huge.open(), SIZE_MAX - 18);
    ASSERT_EQ(OPENTLV_OK, huge.add(end()));
    // A 9-byte root makes the encoding exactly SIZE_MAX.
    ASSERT_EQ(OPENTLV_OK, huge.add(element(t01)));
    expect_add_error(huge, OPENTLV_ERR_LIMIT, element(t02), 1);
}

TEST(DocumentBuilder, RejectsAnUnrepresentableBlockWithoutCallingTheAllocator)
{
    // The bytes are never read past the first tag byte, because the size
    // check precedes allocation.
    static const uint8_t unread = 0x01;
    {
        // The header is exactly SIZE_MAX bytes, so the tag alone overflows a block.
        build b({{SIZE_MAX - 8}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}});
        const opentlv_event_t tagged{
            OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{&unread, SIZE_MAX - 8}, {nullptr, 0}}};
        expect_add_error(b, OPENTLV_ERR_ALLOCATION, tagged, 1);
    }
    // The encoding is exactly SIZE_MAX bytes, but the block adds the node's record.
    build b(widest);
    const opentlv_event_t payload{
        OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{&unread, 1}, {&unread, SIZE_MAX - 9}}};
    expect_add_error(b, OPENTLV_ERR_ALLOCATION, payload, 1);
}

TEST(DocumentBuilder, FailsEachAllocationOnceAndThenAcceptsTheEvent)
{
    build b;
    for (const auto &event : documented_events()) {
        if (event.kind != OPENTLV_EVENT_KIND_END) {
            b.c.storage.fail_at = b.c.storage.requests;
            expect_add_error(b, OPENTLV_ERR_ALLOCATION, event, 1, 1);
            b.c.storage.fail_at = SIZE_MAX;
        }
        const auto requests = b.c.storage.requests;
        ASSERT_EQ(OPENTLV_OK, b.add(event));
        EXPECT_EQ(requests + (event.kind == OPENTLV_EVENT_KIND_END ? 0 : 1), b.c.storage.requests);
    }
    EXPECT_EQ(8U, b.c.classified);
    EXPECT_EQ("20[01=AA 21[]] 02=", describe(b.finish()));
}

TEST(DocumentBuilder, FinishesOnlyWhenNoNodeIsOpenAndOnlyOnce)
{
    // A builder without events publishes an empty document.
    {
        build empty(one_byte, {0, 0, 0});
        EXPECT_EQ("", describe(empty.finish()));
        EXPECT_EQ(0U, revision_of(empty.published));
    }

    build b;
    opentlv_document_t *document = unchanged_document();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_finish(nullptr, &document));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_finish(b.builder, nullptr));
    ASSERT_EQ(OPENTLV_OK, b.add(begin(t20)));
    ASSERT_EQ(OPENTLV_OK, b.add(begin(t21)));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(b.builder, &document));
    ASSERT_EQ(OPENTLV_OK, b.add(end()));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(b.builder, &document));
    EXPECT_EQ(unchanged_document(), document);
    ASSERT_EQ(OPENTLV_OK, b.add(end()));
    const auto published = b.finish();
    EXPECT_EQ(nullptr, b.unfinished());

    // A finished builder holds no document and accepts nothing more.
    const auto requests = b.c.storage.requests;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, b.add(element(t01)));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, b.add(end()));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(b.builder, &document));
    EXPECT_EQ(unchanged_document(), document);
    EXPECT_EQ(requests, b.c.storage.requests);
    EXPECT_EQ(2U, b.c.classified);

    // The published document outlives its builder.
    opentlv_document_builder_destroy(b.builder);
    b.builder = nullptr;
    EXPECT_EQ("20[21[]]", describe(published));
    EXPECT_EQ(1U, b.c.storage.live.count(published));
}

TEST(DocumentBuilder, DestroyReleasesTheUnfinishedDocumentWithoutClassifying)
{
    opentlv_document_builder_destroy(nullptr);
    context c;
    const auto options = c.options();
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
    for (const auto &event : documented_events()) {
        ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &event));
    }
    const auto reopened = begin(t20);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &reopened));
    const auto classified = c.classified;
    const auto requests = c.storage.requests;
    opentlv_document_builder_destroy(builder);
    EXPECT_EQ(classified, c.classified);
    EXPECT_EQ(requests, c.storage.requests);
    EXPECT_TRUE(c.storage.live.empty());

    // A document published before the builder is destroyed stays live.
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &document));
    opentlv_document_destroy(document);
    EXPECT_EQ(1U, c.storage.live.size());
    opentlv_document_builder_destroy(builder);
}

TEST(DocumentBuilder, BuildsAndCancelsAThousandLevelsWithoutRecursion)
{
    constexpr size_t levels = 1000;
    {
        // Cancelling releases every open level.
        build b(two_byte);
        for (size_t i = 0; i < levels; ++i) {
            ASSERT_EQ(OPENTLV_OK, b.add(begin(i % 2 ? t21 : t20)));
        }
        ASSERT_EQ(OPENTLV_OK, b.add(element(t01, aa)));
        EXPECT_EQ(levels + 1, b.c.storage.live.size() - 2);
        expect_accounting(b.unfinished());
    }
    build b(two_byte);
    for (size_t i = 0; i < levels; ++i) {
        ASSERT_EQ(OPENTLV_OK, b.add(begin(t20)));
    }
    for (size_t i = 0; i < levels; ++i) {
        ASSERT_EQ(OPENTLV_OK, b.add(end()));
    }
    const auto document = b.finish();
    auto node = first(document, nullptr);
    size_t depth = 1;
    while (const auto child = first(document, node)) {
        node = child;
        ++depth;
    }
    EXPECT_EQ(levels, depth);
    expect_accounting(document);
}

using owned_document = std::unique_ptr<opentlv_document_t, decltype(&opentlv_document_destroy)>;

TEST(DocumentWireEdit, InsertsNestedAndEmptyConstructedValuesInOrder)
{
    context c;
    const auto options = c.options();
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    const auto child = first(document, root);
    const auto child_view = view(document, child);
    const bytes tag{0x22}, children{0x23, 0x03, 0x03, 0x01, 0xBB, 0x01, 0x00};
    const auto nested = element(tag, children);
    opentlv_frame_t frame{};
    const opentlv_document_node_t *inserted = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed(
                              document, root, child, &nested.element, &frame, 1, &inserted));
    ASSERT_NE(nullptr, inserted);
    EXPECT_EQ(inserted, first(document, root));
    EXPECT_EQ(root, parent_of(document, inserted));
    EXPECT_EQ(child, next(document, inserted));
    EXPECT_EQ(child_view.value.data, view(document, child).value.data);
    EXPECT_EQ("20[22[23[03=BB] 01=] 01=AA 21[]] 02=", describe(document));
    EXPECT_EQ(8U, c.classified);
    EXPECT_EQ(1U, revision_of(document));

    const auto empty = element(t21);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed(document, nullptr, nullptr,
                                                              &empty.element, nullptr, 0, nullptr));
    const auto tail = next(document, root);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed(document, tail, &empty.element,
                                                               nullptr, 0, nullptr));
    EXPECT_EQ("20[22[23[03=BB] 01=] 01=AA 21[]] 21[] 21[]", describe(document));
    EXPECT_EQ(3U, revision_of(document));
    expect_accounting(document);
}

TEST(DocumentWireEdit, ReplacesInPlaceAndCopiesBytesBorrowedFromTheRemovedSubtree)
{
    context c;
    // Both the tag and the encoded children for the replacement live inside the old subtree.
    const bytes input{0x24, 0x10, 0x04, 0x00, 0x20, 0x0A, 0x01, 0x06, 0x21, 0x04,
                      0x02, 0x02, 0xAA, 0xBB, 0x06, 0x00, 0x03, 0x00, 0x05, 0x00};
    const auto options = c.options(one_byte, {3, 7, input.size()});
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, input, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto parent = first(document, nullptr);
    const auto previous = first(document, parent);
    const auto target = next(document, previous);
    const auto sibling = next(document, target);
    const auto sibling_view = view(document, sibling);
    const auto source = first(document, target);
    const opentlv_element_t alias{view(document, target).tag, view(document, source).value};
    opentlv_frame_t frame{};
    const opentlv_document_node_t *replacement = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed(document, target, &alias, &frame, 1,
                                                               &replacement));
    EXPECT_EQ(0U, c.storage.live.count(target));
    EXPECT_EQ(0U, c.storage.live.count(source));
    EXPECT_EQ(replacement, next(document, previous));
    EXPECT_EQ(sibling, next(document, replacement));
    EXPECT_EQ(sibling_view.tag.data, view(document, sibling).tag.data);
    EXPECT_EQ("24[04= 20[21[02=AABB]] 03=] 05=", describe(document));
    EXPECT_EQ(1U, revision_of(document));
    expect_accounting(document);
}

TEST(DocumentWireEdit, RejectsInvalidPositionsBeforeReadingOrAllocating)
{
    context c;
    const auto options = c.options();
    opentlv_document_t *document = nullptr, *other = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &other));
    const owned_document foreign_document(other, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    const auto primitive = first(document, root);
    const auto foreign = first(other, nullptr);
    const auto empty = element(t20);
    const auto state = take(document, c);
    const auto calls = c.classified;
    const auto requests = c.storage.requests;
    for (const auto parent : {root, primitive, foreign}) {
        const opentlv_document_node_t *output = root;
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_document_insert_constructed(document, parent, foreign, &empty.element,
                                                      nullptr, 0, &output));
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_document_insert_subtree(document, parent, next(document, root),
                                                  documented.data(), 7, nullptr, 0, &output));
        EXPECT_EQ(root, output);
    }
    const opentlv_document_node_t *output = root;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_replace_constructed(
                                           document, foreign, &empty.element, nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace_constructed(
                                        document, nullptr, &empty.element, nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_insert_constructed(document, root, nullptr, &empty.element, nullptr,
                                                  1, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert_subtree(
                                        document, root, nullptr, nullptr, 1, nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_insert_constructed(nullptr, root, nullptr, &empty.element, nullptr,
                                                  0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert_constructed(
                                        document, root, nullptr, nullptr, nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace_constructed(
                                        nullptr, root, &empty.element, nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_replace_constructed(document, root, nullptr, nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace_constructed(
                                        document, root, &empty.element, nullptr, 1, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_insert_subtree(nullptr, root, nullptr, documented.data(), 7, nullptr,
                                              0, &output));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_insert_subtree(document, root, nullptr, documented.data(), 7,
                                              nullptr, 1, &output));
    EXPECT_EQ(root, output);
    EXPECT_TRUE(state == take(document, c));
    EXPECT_EQ(calls, c.classified);
    EXPECT_EQ(requests, c.storage.requests);
}

TEST(DocumentWireEdit, RejectsBadValuesAndSelectedSpansAtomically)
{
    context c;
    const auto options = c.options();
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    const auto state = take(document, c);
    const opentlv_document_node_t *output = root;
    opentlv_frame_t frames[2]{};
    const auto replace = [&](const bytes &tag, const bytes &value) {
        const auto input = element(tag, value);
        const auto result = opentlv_document_replace_constructed(document, root, &input.element,
                                                                 frames, 2, &output);
        EXPECT_EQ(root, output);
        EXPECT_TRUE(state == take(document, c));
        return result;
    };
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, replace(t01, {}));
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE, replace({}, {}));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, replace(t20, bytes(256, 0)));
    EXPECT_EQ(OPENTLV_ERR_NESTING, replace({rejected}, {}));
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, replace(t20, {0x01, 0x00, 0x02, 0x01}));
    EXPECT_EQ(OPENTLV_ERR_NESTING, replace(t20, {0x21, 0x01, 0x01}));
    EXPECT_EQ(OPENTLV_ERR_NESTING, replace(t20, {rejected, 0x00}));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, replace(t20, {ends, 0x00}));
    const auto insert = [&](const bytes &input) {
        const auto result = opentlv_document_insert_subtree(document, root, nullptr, input.data(),
                                                            input.size(), frames, 2, &output);
        EXPECT_EQ(root, output);
        EXPECT_TRUE(state == take(document, c));
        return result;
    };
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, insert({}));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, insert(documented));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, insert({0x01, 0x00, 0xFF}));
    EXPECT_EQ(OPENTLV_ERR_TRUNCATED, insert({0x20, 0x03, 0x01, 0x01}));
    EXPECT_EQ(OPENTLV_ERR_NESTING, insert({0x20, 0x02, 0x01, 0x01}));
}

TEST(DocumentWireEdit, AppliesWorkspaceAndDestinationLimitsAtTheirBoundaries)
{
    const bytes input{0x24, 0x02, 0x20, 0x00};
    const bytes children{0x21, 0x02, 0x01, 0x00};
    const auto nested = element(t20, children);
    opentlv_frame_t frames[2]{};
    for (const limits limit :
         {limits{2, 4, 8}, limits{3, 3, 8}, limits{3, 4, 7}, limits{3, 4, 8}}) {
        SCOPED_TRACE(limit.depth);
        SCOPED_TRACE(limit.nodes);
        SCOPED_TRACE(limit.size);
        context c;
        const auto options = c.options(one_byte, limit);
        opentlv_document_t *document = nullptr;
        ASSERT_EQ(OPENTLV_OK, parse(options, input, 2, &document));
        const owned_document owned(document, opentlv_document_destroy);
        const auto root = first(document, nullptr);
        const auto target = first(document, root);
        const auto state = take(document, c);
        const opentlv_document_node_t *output = root;
        EXPECT_EQ(limit.size == 7 ? OPENTLV_ERR_LIMIT : OPENTLV_ERR_DEPTH,
                  opentlv_document_replace_constructed(document, target, &nested.element, nullptr,
                                                       0, &output));
        EXPECT_EQ(root, output);
        EXPECT_TRUE(state == take(document, c));
        const auto result = opentlv_document_replace_constructed(document, target, &nested.element,
                                                                 frames, 1, &output);
        if (limit.depth == 2 || limit.nodes == 3 || limit.size == 7) {
            EXPECT_EQ(limit.depth == 2 ? OPENTLV_ERR_DEPTH : OPENTLV_ERR_LIMIT, result);
            EXPECT_EQ(root, output);
            EXPECT_TRUE(state == take(document, c));
        } else {
            EXPECT_EQ(OPENTLV_OK, result);
            EXPECT_EQ(first(document, root), output);
            EXPECT_EQ("24[20[21[01=]]]", describe(document));
            EXPECT_EQ(1U, revision_of(document));
            expect_accounting(document);
        }
    }

    context c;
    // A one-byte length bounds even the outermost ancestor of the destination.
    bytes full{0x24, 0xFF, 0x20, 0x00, 0x01, 0xFB};
    full.resize(257);
    const auto options = c.options();
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, full, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    const auto target = first(document, root);
    const auto state = take(document, c);
    const uint8_t selected[]{0x21, 0x00};
    const opentlv_document_node_t *output = root;
    EXPECT_EQ(OPENTLV_ERR_DEPTH,
              opentlv_document_insert_subtree(document, target, nullptr, selected, sizeof selected,
                                              nullptr, 0, &output));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_insert_subtree(document, target, nullptr, selected, sizeof selected,
                                              frames, 1, &output));
    EXPECT_EQ(root, output);
    EXPECT_TRUE(state == take(document, c));
}

TEST(DocumentWireEdit, AccountsForTheEntireNestedSubtreeAtNodeAndSizeLimits)
{
    // Inside 24, the three-node subtree 20 has siblings on both sides.
    const bytes input{0x24, 0x0D, 0x01, 0x01, 0xAA, 0x20, 0x05, 0x02, 0x01,
                      0xBB, 0x21, 0x00, 0x03, 0x01, 0xCC, 0x04, 0x01, 0xDD};
    // Three constructed levels, two sibling branches and a nonempty payload.
    const bytes selected{0x25, 0x0D, 0x26, 0x08, 0x27, 0x04, 0x05, 0x02,
                         0xAB, 0xCD, 0x28, 0x00, 0x06, 0x01, 0xEF};
    const opentlv_element_t constructed{{selected.data(), 1},
                                        {selected.data() + 2, selected.size() - 2}};
    constexpr size_t input_nodes = 7, selected_nodes = 6;
    constexpr size_t replaced_nodes = 3, replaced_size = 7;
    const struct {
        size_t missing_nodes;
        size_t missing_bytes;
        size_t allocations;
        opentlv_result_t result;
    } cases[]{
        {0, 0, selected_nodes, OPENTLV_OK},
        {1, 0, selected_nodes - 1, OPENTLV_ERR_LIMIT},
        {0, 1, 0, OPENTLV_ERR_LIMIT},
    };

    for (const bool replace : {false, true}) {
        SCOPED_TRACE(replace ? "replace constructed value" : "insert selected subtree");
        const size_t final_nodes = input_nodes + selected_nodes - (replace ? replaced_nodes : 0);
        const size_t final_size = input.size() + selected.size() - (replace ? replaced_size : 0);
        for (const auto &test : cases) {
            SCOPED_TRACE(test.missing_nodes);
            SCOPED_TRACE(test.missing_bytes);
            context c;
            const auto options = c.options(
                one_byte, {4, final_nodes - test.missing_nodes, final_size - test.missing_bytes});
            opentlv_document_t *document = nullptr;
            ASSERT_EQ(OPENTLV_OK, parse(options, input, 3, &document));
            const owned_document owned(document, opentlv_document_destroy);

            // Start the wire edit with a nonzero revision and the same encoding.
            const auto tail = next(document, first(document, nullptr));
            const auto tail_view = view(document, tail);
            ASSERT_EQ(OPENTLV_OK, opentlv_document_replace(document, tail, &tail_view, nullptr));
            const auto handles = [&] {
                const auto root = first(document, nullptr);
                const auto left = first(document, root);
                const auto target = next(document, left);
                const auto child = first(document, target);
                return std::array{root,
                                  left,
                                  target,
                                  child,
                                  next(document, child),
                                  next(document, target),
                                  next(document, root)};
            };
            const auto original = handles();
            const auto [root, left, target, child, empty, right, last] = original;
            const auto state = take(document, c);
            std::vector<opentlv_element_t> views;
            for (const auto node : original) {
                views.push_back(view(document, node));
            }

            opentlv_frame_t frames[3]{};
            const auto allocations = c.storage.requests;
            const opentlv_document_node_t *output = last;
            const auto result =
                replace ? opentlv_document_replace_constructed(document, target, &constructed,
                                                               frames, 2, &output)
                        : opentlv_document_insert_subtree(document, root, target, selected.data(),
                                                          selected.size(), frames, 3, &output);
            ASSERT_EQ(test.result, result);
            EXPECT_EQ(test.allocations, c.storage.requests - allocations);

            if (result == OPENTLV_OK) {
                ASSERT_NE(nullptr, output);
                EXPECT_EQ(output, next(document, left));
                EXPECT_EQ(root, parent_of(document, output));
                EXPECT_EQ(replace ? right : target, next(document, output));
                EXPECT_EQ(last, next(document, root));
                if (replace) {
                    for (const auto removed : {target, child, empty}) {
                        EXPECT_EQ(0U, c.storage.live.count(removed));
                    }
                }
                const auto committed = take(document, c);
                EXPECT_EQ(final_nodes, committed.nodes);
                EXPECT_EQ(final_size, committed.size);
                EXPECT_EQ(2U, committed.revision);
                EXPECT_EQ(
                    replace ? "24[01=AA 25[26[27[05=ABCD] 28[]] 06=EF] 03=CC] 04=DD"
                            : "24[01=AA 25[26[27[05=ABCD] 28[]] 06=EF] 20[02=BB 21[]] 03=CC] 04=DD",
                    committed.tree);
                expect_accounting(document);
                continue;
            }

            EXPECT_EQ(last, output);
            EXPECT_TRUE(state == take(document, c));
            ASSERT_EQ(original, handles());
            for (size_t i = 0; i < original.size(); ++i) {
                const auto current = view(document, original[i]);
                EXPECT_EQ(views[i].tag.data, current.tag.data);
                EXPECT_EQ(views[i].value.data, current.value.data);
            }
        }
    }
}

TEST(DocumentWireEdit, ReleasesDetachedNodesAfterEveryAllocationFailure)
{
    context c;
    const auto options = c.options();
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    const auto child = first(document, root);
    const auto child_view = view(document, child);
    const auto state = take(document, c);
    opentlv_frame_t frames[2]{};
    const opentlv_element_t value{{documented.data(), 1}, {documented.data() + 2, 5}};
    const auto fail_each = [&](const auto &operation) {
        for (size_t request = 0; request < 3; ++request) {
            SCOPED_TRACE(request);
            c.storage.fail_at = c.storage.requests + request;
            const opentlv_document_node_t *output = child;
            EXPECT_EQ(OPENTLV_ERR_ALLOCATION, operation(&output));
            EXPECT_EQ(child, output);
            EXPECT_TRUE(state == take(document, c));
            EXPECT_EQ(root, first(document, nullptr));
            EXPECT_EQ(child, first(document, root));
            EXPECT_EQ(child_view.value.data, view(document, child).value.data);
            EXPECT_EQ(0xAA, child_view.value.data[0]);
        }
    };
    fail_each([&](const opentlv_document_node_t **node) {
        return opentlv_document_insert_constructed(document, root, child, &value, frames, 2, node);
    });
    fail_each([&](const opentlv_document_node_t **node) {
        return opentlv_document_replace_constructed(document, root, &value, frames, 2, node);
    });
    fail_each([&](const opentlv_document_node_t **node) {
        return opentlv_document_insert_subtree(document, root, child, documented.data(), 7, frames,
                                               2, node);
    });
}

constexpr uint32_t located = OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS;

// node's location as offset+size, or - when it has none.
std::string location_of(const opentlv_document_t *document, const opentlv_document_node_t *node)
{
    opentlv_document_source_location_t location{SIZE_MAX, SIZE_MAX};
    EXPECT_EQ(OPENTLV_OK, opentlv_document_source_location(document, node, &location));
    if (location.size == 0) {
        EXPECT_EQ(0U, location.offset);
        return "-";
    }
    return std::to_string(location.offset) + '+' + std::to_string(location.size);
}

// Every node in wire order, without recursion.
std::vector<const opentlv_document_node_t *> preorder(const opentlv_document_t *document)
{
    std::vector<const opentlv_document_node_t *> out;
    for (auto node = first(document, nullptr); node;) {
        out.push_back(node);
        if (const auto child = first(document, node)) {
            node = child;
            continue;
        }
        auto sibling = next(document, node);
        while (!sibling && (node = parent_of(document, node)) != nullptr) {
            sibling = next(document, node);
        }
        node = sibling;
    }
    return out;
}

// The location of every node in wire order.
std::string locations(const opentlv_document_t *document)
{
    std::string out;
    for (const auto node : preorder(document)) {
        out += (out.empty() ? "" : " ") + location_of(document, node);
    }
    return out;
}

TEST(DocumentSourceLocation, RecordsParsedExtentsOnlyInTheBlocksOfADocumentThatAsks)
{
    context plain, recorded;
    opentlv_document_t *without = nullptr, *with = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(plain.options(), documented, 2, &without));
    const owned_document owned_without(without, opentlv_document_destroy);
    ASSERT_EQ(OPENTLV_OK, parse(recorded.options(one_byte, {}, located), documented, 2, &with));
    const owned_document owned_with(with, opentlv_document_destroy);
    EXPECT_EQ("- - - -", locations(without));
    EXPECT_EQ("0+7 2+3 5+2 7+2", locations(with));
    EXPECT_EQ(describe(without), describe(with));
    EXPECT_EQ(plain.classified, recorded.classified);
    EXPECT_EQ(0U, revision_of(with));

    fixture_document_t state{};
    fixture_inspect_document(without, &state);
    EXPECT_EQ(0U, state.location_size);
    fixture_inspect_document(with, &state);
    EXPECT_EQ(sizeof(opentlv_document_source_location_t), state.location_size);
    // Both documents allocate one block per node, but only the second one
    // makes each block larger.
    const auto bare_nodes = preorder(without), located_nodes = preorder(with);
    ASSERT_EQ(4U, bare_nodes.size());
    ASSERT_EQ(4U, located_nodes.size());
    EXPECT_EQ(plain.storage.live.size(), recorded.storage.live.size());
    for (size_t i = 0; i < bare_nodes.size(); ++i) {
        SCOPED_TRACE(i);
        fixture_node_t bare{}, extended{};
        fixture_inspect_node(without, bare_nodes[i], &bare);
        fixture_inspect_node(with, located_nodes[i], &extended);
        // Without locations, the block ends with the tag or the payload.
        const auto end = bare.element.tag.data + bare.element.tag.size +
                         static_cast<size_t>(bare.element.value.size);
        EXPECT_EQ(static_cast<const uint8_t *>(bare.block) + bare.block_size, end);
        EXPECT_EQ(plain.storage.live.at(bare.block), bare.block_size);
        EXPECT_EQ(bare.block_size + sizeof(opentlv_document_source_location_t),
                  extended.block_size);
        EXPECT_EQ(recorded.storage.live.at(extended.block), extended.block_size);
    }
}

TEST(DocumentSourceLocation, RejectsUnknownFlagsAfterTheFormatAndBeforeAllocating)
{
    context c;
    opentlv_document_t *document = unchanged_document();
    opentlv_document_builder_t *builder = unchanged_builder();
    for (const uint32_t flags : {2U, 0x80000000U, located | 4U}) {
        SCOPED_TRACE(flags);
        const auto options = c.options(one_byte, {}, flags);
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_create(&options, &document));
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, parse(options, documented, 2, &document));
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_create(&options, &builder));
        // An invalid format is reported first.
        const auto overflowing =
            c.options({{SIZE_MAX}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {}, flags);
        EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_document_create(&overflowing, &document));
    }
    EXPECT_EQ(unchanged_document(), document);
    EXPECT_EQ(unchanged_builder(), builder);
    EXPECT_EQ(0U, c.storage.requests);
    EXPECT_EQ(0U, c.classified);
}

TEST(DocumentSourceLocation, RejectsMissingArgumentsAndNodesOfAnotherDocument)
{
    context c;
    const auto options = c.options(one_byte, {}, located);
    opentlv_document_t *document = nullptr, *other = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    ASSERT_EQ(OPENTLV_OK, parse(options, documented, 2, &other));
    const owned_document owned_other(other, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    opentlv_document_source_location_t location{11, 13};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_source_location(nullptr, root, &location));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_source_location(document, nullptr, &location));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_source_location(document, root, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_source_location(other, root, &location));
    EXPECT_EQ(11U, location.offset);
    EXPECT_EQ(13U, location.size);
    EXPECT_EQ(0U, revision_of(document));
}

TEST(DocumentSourceLocation, BuilderRecordsEachEventsOffsetAndDeclaredSize)
{
    // The documented events at their offsets in a stream, after 100 other bytes.
    auto events = documented_events();
    const size_t offsets[] = {100, 102, 105, 105, 100, 107};
    for (size_t i = 0; i < events.size(); ++i) {
        events[i].offset = offsets[i];
    }
    events[0].element.value = {nullptr, 5};
    for (const uint32_t flags : {0U, located}) {
        SCOPED_TRACE(flags);
        build b(one_byte, {}, flags);
        for (const auto &event : events) {
            ASSERT_EQ(OPENTLV_OK, b.add(event));
        }
        EXPECT_EQ(flags ? "100+7 102+3 105+2 107+2" : "- - - -", locations(b.finish()));
    }
    // A BEGIN's declared size is recorded without comparing it to its children.
    build b(one_byte, {}, located);
    auto container = begin(t20);
    container.offset = 3;
    container.element.value.size = 77;
    ASSERT_EQ(OPENTLV_OK, b.add(container));
    ASSERT_EQ(OPENTLV_OK, b.add(element(t01, aa)));
    ASSERT_EQ(OPENTLV_OK, b.add(end()));
    EXPECT_EQ("3+79 0+3", locations(b.finish()));
    EXPECT_EQ("20[01=AA]", describe(b.published));
}

TEST(DocumentSourceLocation, BuilderRejectsALocationPastSIZE_MAXBeforeClassifying)
{
    build b(one_byte, {}, located);
    // The last element of the address space ends exactly at SIZE_MAX.
    auto last = element(t01, aa);
    last.offset = SIZE_MAX - 3;
    ASSERT_EQ(OPENTLV_OK, b.add(last));
    ++last.offset;
    expect_add_error(b, OPENTLV_ERR_OVERFLOW, last, 0);
    // A BEGIN's header and declared value size must fit, and so must its end.
    auto container = begin(t20);
    container.element.value.size = SIZE_MAX - 2;
    ASSERT_EQ(OPENTLV_OK, b.add(container));
    ASSERT_EQ(OPENTLV_OK, b.add(end()));
    container.offset = 1;
    expect_add_error(b, OPENTLV_ERR_OVERFLOW, container, 0);
    container.offset = 0;
    container.element.value.size = SIZE_MAX - 1;
    expect_add_error(b, OPENTLV_ERR_OVERFLOW, container, 0);
    container.element.value.size = UINT64_MAX;
    expect_add_error(b, OPENTLV_ERR_OVERFLOW, container, 0);
    // The event's own checks come first, and the location check precedes the
    // classifier.
    const bytes wide{0x01, 0x02}, refused{rejected};
    auto mismatched = element(wide);
    mismatched.offset = SIZE_MAX;
    expect_add_error(b, OPENTLV_ERR_INVALID_TAG_SIZE, mismatched, 0);
    auto unclassified_event = element(refused);
    unclassified_event.offset = SIZE_MAX;
    expect_add_error(b, OPENTLV_ERR_OVERFLOW, unclassified_event, 0);
    EXPECT_EQ(std::to_string(SIZE_MAX - 3) + "+3 0+" + std::to_string(SIZE_MAX),
              locations(b.finish()));

    // Without locations, the builder ignores the offset and the declared size.
    build plain;
    last.offset = SIZE_MAX;
    ASSERT_EQ(OPENTLV_OK, plain.add(last));
    container.offset = SIZE_MAX;
    ASSERT_EQ(OPENTLV_OK, plain.add(container));
    ASSERT_EQ(OPENTLV_OK, plain.add(end()));
    EXPECT_EQ("- -", locations(plain.finish()));
}

TEST(DocumentSourceLocation, EditsKeepRecordedLocationsAndImportEachSubtreeFromItsOwnInput)
{
    context c;
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(c.options(one_byte, {}, located), documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto root = first(document, nullptr);
    const auto child = first(document, root);
    const auto tail = next(document, root);
    opentlv_frame_t frames[2]{};

    // The new node lies at 0 of its encoding, and its children follow its header.
    const bytes t22{0x22}, children{0x23, 0x03, 0x03, 0x01, 0xBB, 0x01, 0x00};
    const auto nested = element(t22, children);
    const opentlv_document_node_t *inserted = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed(
                              document, root, child, &nested.element, frames, 2, &inserted));
    EXPECT_EQ("20[22[23[03=BB] 01=] 01=AA 21[]] 02=", describe(document));
    // Root 20 has grown, but it keeps its extent in the parsed input.
    EXPECT_EQ("0+7 0+9 2+5 4+3 7+2 2+3 5+2 7+2", locations(document));

    // A selected span starts at 0, wherever it lies in the caller's buffer.
    const bytes source{0x02, 0x00, 0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_insert_subtree(document, nullptr, nullptr, source.data() + 2, 7,
                                              frames, 2, nullptr));
    EXPECT_EQ("0+7 0+9 2+5 4+3 7+2 2+3 5+2 7+2 0+7 2+3 5+2", locations(document));

    // Nodes copied from an element have no location.
    const bytes t04{0x04};
    const opentlv_element_t plain{{t04.data(), 1}, {nullptr, 0}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(document, root, nullptr, &plain, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace(document, child, &plain, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed(document, tail, &nested.element,
                                                               frames, 2, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(document, inserted));
    EXPECT_EQ("20[04= 21[] 04=] 22[23[03=BB] 01=] 20[01=AA 21[]]", describe(document));
    EXPECT_EQ("0+7 - 5+2 - 0+9 2+5 4+3 7+2 0+7 2+3 5+2", locations(document));
    EXPECT_EQ(6U, revision_of(document));
    expect_accounting(document);
}

TEST(DocumentSourceLocation, ReleasesEveryLocatedBlockAfterEachAllocationFailure)
{
    // The parse requests the record and then one block per node.
    for (size_t request = 0; request < 5; ++request) {
        SCOPED_TRACE(request);
        context c;
        c.storage.fail_at = request;
        opentlv_document_t *document = unchanged_document();
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION,
                  parse(c.options(one_byte, {}, located), documented, 2, &document));
        EXPECT_EQ(unchanged_document(), document);
        EXPECT_TRUE(c.storage.live.empty());
    }
    context c;
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, parse(c.options(one_byte, {}, located), documented, 2, &document));
    const owned_document owned(document, opentlv_document_destroy);
    const auto state = take(document, c);
    opentlv_frame_t frames[2]{};
    for (size_t request = 0; request < 3; ++request) {
        SCOPED_TRACE(request);
        c.storage.fail_at = c.storage.requests + request;
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION,
                  opentlv_document_insert_subtree(document, nullptr, nullptr, documented.data(), 7,
                                                  frames, 2, nullptr));
        EXPECT_TRUE(state == take(document, c));
        EXPECT_EQ("0+7 2+3 5+2 7+2", locations(document));
    }
}

TEST(DocumentSourceLocation, CountsTheLocationInTheLargestRepresentableBlock)
{
    // The payload is never read, because no block is allocated for it.
    static const uint8_t unread = 0x01;
    // An empty primitive's block holds the node's record and a one-byte tag.
    size_t record = 0;
    {
        build b(widest);
        ASSERT_EQ(OPENTLV_OK, b.add(element(t01)));
        fixture_node_t state{};
        fixture_inspect_node(b.unfinished(), first(b.unfinished(), nullptr), &state);
        record = state.block_size - 1;
    }
    // This payload makes a block of exactly SIZE_MAX bytes without a
    // location, so the allocator is asked for it and refuses.
    const opentlv_event_t payload{
        OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{&unread, 1}, {&unread, SIZE_MAX - record - 1}}};
    {
        build b(widest);
        b.c.storage.fail_at = b.c.storage.requests;
        expect_add_error(b, OPENTLV_ERR_ALLOCATION, payload, 1, 1);
    }
    // A location would make the same block larger than SIZE_MAX.
    build b(widest, {}, located);
    expect_add_error(b, OPENTLV_ERR_ALLOCATION, payload, 1, 0);
}

} // namespace
