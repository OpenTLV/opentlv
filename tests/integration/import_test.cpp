#include "../document/heap.hpp"
#include "generator.hpp"
#include "import_model.hpp"

#include <opentlv/document/document.h>
#include <opentlv/document/import.h>
#include <opentlv/io/reader/tree_reader.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The implementation of docs/document-import.md against the import model.
// Parsing must return the model's result, classify the same tags in the same
// order and publish the model's tree, also when any allocation request
// fails. The builder must return the model's result for every event.

namespace {

using document_model::none;
using document_test::heap;
using import_model::bytes;
using integration_test::generator;

constexpr size_t unlimited = SIZE_MAX;

const opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};

// Formats with one-, two- and three-byte tags, length fields of one, two and
// four bytes, and both byte orders.
const opentlv_fixed_format_t formats[] = {
    {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{2}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
    {{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{3}, {1, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
};

// Root 20 holds 01 = AA and an empty 21, and root 02 is empty.
const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

// The Document model's policy, recording each tag in the order it is classified.
opentlv_result_t record(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    auto &tags = *static_cast<std::string *>(context);
    tags += (tags.empty() ? "" : " ") + import_model::hex(tag->data, tag->size);
    size_t calls = 0;
    return document_model::classify(&calls, tag, kind);
}

// The shape of a random input: tags 20 to 2F are constructed and every other
// tag is written as a primitive, including the tags that make the policy
// misbehave.
opentlv_result_t shape(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    *kind = (tag->data[0] & 0xF0) == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

opentlv_document_t *unchanged_document()
{
    static int marker;
    return reinterpret_cast<opentlv_document_t *>(&marker);
}

// The document's depth-first events, with views of its owned bytes. The walk
// does not recurse.
std::vector<opentlv_event_t> document_events(const opentlv_document_t *document)
{
    std::vector<opentlv_event_t> out;
    size_t depth = 0;
    const opentlv_document_node_t *node = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, nullptr, &node));
    while (node) {
        opentlv_element_t element{};
        opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node, &element));
        EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, node, &kind));
        const bool begin = kind == OPENTLV_KIND_CONSTRUCTED;
        out.push_back(
            {begin ? OPENTLV_EVENT_KIND_BEGIN : OPENTLV_EVENT_KIND_ELEMENT, depth, 0, element});
        const opentlv_document_node_t *following = nullptr;
        if (begin) {
            EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, node, &following));
            if (following) {
                ++depth;
                node = following;
                continue;
            }
            out.push_back({OPENTLV_EVENT_KIND_END, depth, 0, {}});
        }
        EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &following));
        while (!following && depth > 0) {
            EXPECT_EQ(OPENTLV_OK, opentlv_document_parent(document, node, &node));
            --depth;
            out.push_back({OPENTLV_EVENT_KIND_END, depth, 0, {}});
            EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &following));
        }
        node = following;
    }
    return out;
}

// A published document matches the model's tree, starts at revision 0 and
// encodes as the input that it was parsed from.
void expect_published(const opentlv_document_t *document, const document_model::model &tree,
                      const opentlv_fixed_format_t &format, const bytes *input)
{
    const auto events = document_events(document);
    EXPECT_EQ(import_model::describe(import_model::events(tree)), import_model::describe(events));
    uint64_t revision = UINT64_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &revision));
    EXPECT_EQ(0U, revision);
    if (input) {
        const opentlv_classifier_t classifier{shape, nullptr};
        const auto encoded = structure_model::write(events, format, classifier, SIZE_MAX);
        EXPECT_EQ(OPENTLV_OK, encoded.result);
        EXPECT_EQ(*input, encoded.bytes);
    }
}

// A random sequence of roots up to five levels deep, written with the
// reference writer and then sometimes cut, changed or extended. Tags F0 to
// F2 make the policy misbehave, and long payloads reach the length field.
bytes random_input(generator &g, const opentlv_fixed_format_t &format)
{
    std::deque<bytes> kept; // Event bytes, which must not move.
    std::vector<opentlv_event_t> events;
    size_t open = 0;
    for (size_t budget = 1 + g.below(14); budget > 0 || open > 0;) {
        if (open > 0 && (budget == 0 || g.chance(30))) {
            events.push_back({OPENTLV_EVENT_KIND_END, 0, 0, {}});
            --open;
            continue;
        }
        --budget;
        bytes &tag = kept.emplace_back(format.identifier.size, 0x00);
        for (auto &byte : tag) {
            byte = static_cast<uint8_t>(g.next());
        }
        const size_t roll = g.below(100);
        const bool begin = roll < 40 && open < 5;
        if (begin) {
            tag[0] = static_cast<uint8_t>(0x20 | g.below(16));
        } else if (roll < 45) {
            tag[0] = static_cast<uint8_t>(document_model::rejected + g.below(3));
        } else {
            tag[0] = static_cast<uint8_t>(0x01 + g.below(15));
        }
        if (begin) {
            events.push_back(
                {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{tag.data(), tag.size()}, {nullptr, 0}}});
            ++open;
            continue;
        }
        const size_t size = g.chance(70)   ? g.below(4)
                            : g.chance(80) ? g.below(40)
                                           : 240 + g.below(30);
        bytes &payload = kept.emplace_back(size, 0x00);
        for (auto &byte : payload) {
            byte = static_cast<uint8_t>(g.next());
        }
        events.push_back({OPENTLV_EVENT_KIND_ELEMENT,
                          0,
                          0,
                          {{tag.data(), tag.size()}, {payload.data(), payload.size()}}});
    }
    // A value too long for its length field stops the writer. The committed
    // bytes still make an input, with zeros in the open lengths.
    const opentlv_classifier_t classifier{shape, nullptr};
    bytes input = structure_model::write(events, format, classifier, SIZE_MAX).bytes;
    const size_t roll = g.below(100);
    if (!input.empty() && roll < 15) {
        input.resize(g.below(input.size()));
    } else if (!input.empty() && roll < 30) {
        input[g.below(input.size())] = static_cast<uint8_t>(g.next());
    } else if (roll < 35) {
        for (size_t extra = 1 + g.below(3); extra > 0; --extra) {
            input.push_back(static_cast<uint8_t>(g.next()));
        }
    }
    return input;
}

struct limits {
    size_t capacity, depth, nodes, size;
};

// Parse input with the implementation and the model, failing allocation
// request 0, then request 1, and so on, until the parse makes no request
// that fails. The model refuses the record for request 0 and the node of
// the k-th BEGIN or ELEMENT for request k.
void compare_parse(const bytes &input, const opentlv_fixed_format_t &format, const limits &limit,
                   std::map<opentlv_result_t, size_t> &seen, size_t &injected)
{
    size_t calls = 0;
    const opentlv_classifier_t counted{document_model::classify, &calls};
    std::vector<size_t> node_events;
    const auto trace = structure_model::read(input, format, counted, limit.capacity);
    for (size_t i = 0; i < trace.events.size(); ++i) {
        if (trace.events[i].kind != OPENTLV_EVENT_KIND_END) {
            node_events.push_back(i);
        }
    }
    for (size_t point = 0;; ++point) {
        SCOPED_TRACE(testing::Message() << "allocation request " << point);
        std::string expected_tags, tags;
        const opentlv_classifier_t expected_classifier{record, &expected_tags};
        const size_t refused = point == 0                       ? import_model::record
                               : point - 1 < node_events.size() ? node_events[point - 1]
                                                                : none;
        const auto model = import_model::parse(input, format, expected_classifier, limit.capacity,
                                               limit.depth, limit.nodes, limit.size, refused);

        heap storage;
        storage.fail_at = point;
        const opentlv_allocator_t allocator = storage.allocator();
        const opentlv_document_options_t options{
            format, {record, &tags}, &allocator, limit.depth, limit.nodes, limit.size, 0};
        std::vector<opentlv_frame_t> frames(limit.capacity);
        opentlv_document_t *document = unchanged_document();
        const auto result = opentlv_document_parse(
            &options, input.empty() ? nullptr : input.data(), input.size(),
            frames.empty() ? nullptr : frames.data(), frames.size(), &document);
        EXPECT_EQ(model.result, result);
        EXPECT_EQ(expected_tags, tags);
        if (result == OPENTLV_OK) {
            expect_published(document, model.built.tree(), format, &input);
            opentlv_document_destroy(document);
        } else {
            EXPECT_EQ(unchanged_document(), document);
        }
        EXPECT_TRUE(storage.live.empty());
        ++seen[result];
        if (storage.failures == 0 || ::testing::Test::HasFailure()) {
            return;
        }
        ++injected;
    }
}

TEST(DocumentImport, ParsesLikeTheModelWithAnAllocationFailureAtEveryRequest)
{
    // Workspaces and limits from zero to unlimited, so that each boundary is reached.
    const size_t capacities[] = {0, 1, 2, 3, 5};
    const size_t depths[] = {0, 1, 2, 4, unlimited};
    const size_t node_limits[] = {0, 1, 3, 8, unlimited};
    const size_t sizes[] = {0, 4, 16, 64, unlimited};
    std::map<opentlv_result_t, size_t> seen;
    size_t injected = 0;
    for (uint64_t seed = 1; seed <= 400 && !HasFailure(); ++seed) {
        generator g(seed);
        const auto &format = formats[g.below(4)];
        const bytes input = random_input(g, format);
        const bool generous = g.chance(40);
        const limits limit{capacities[g.below(5)], generous ? unlimited : depths[g.below(5)],
                           generous ? unlimited : node_limits[g.below(5)],
                           generous ? unlimited : sizes[g.below(5)]};
        compare_parse(input, format, limit, seen, injected);
        if (HasFailure()) {
            ADD_FAILURE() << "The failures above come from seed " << seed << ", input "
                          << import_model::hex(input.data(), input.size()) << '.';
        }
    }
    // The inputs reach every documented outcome of a parse.
    for (const auto result :
         {OPENTLV_OK, OPENTLV_ERR_TRUNCATED, OPENTLV_ERR_NESTING, OPENTLV_ERR_INVALID_ARG,
          OPENTLV_ERR_DEPTH, OPENTLV_ERR_LIMIT, OPENTLV_ERR_ALLOCATION}) {
        EXPECT_NE(0U, seen[result]) << opentlv_result_string(result);
    }
    EXPECT_LT(500U, injected);
}

TEST(DocumentImport, ParsesTheModelVectorsLikeTheModel)
{
    struct example {
        bytes input;
        limits limit;
    };
    const example examples[] = {
        {documented, {2, 2, unlimited, unlimited}},
        {{}, {0, 0, 0, 0}},
        {{0x01, 0x01, 0xAA, 0x20, 0x07, 0x01, 0x00, 0x01, 0x01, 0xBB, 0x22, 0x00, 0x01, 0x01, 0xCC},
         {2, 2, unlimited, unlimited}},
        {{0x02, 0x00, 0x20, 0x05, 0x01, 0x01, 0xAA}, {2, 2, unlimited, unlimited}},
        {{0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB}, {2, 2, unlimited, unlimited}},
        {{0x20, 0x04, 0x21, 0x02, 0x22, 0x00}, {2, 3, unlimited, unlimited}},
        {{0x20, 0x04, 0x21, 0x02, 0x22, 0x00}, {3, 2, unlimited, unlimited}},
        {{0x01, 0x00, 0x20, 0x00}, {0, 1, unlimited, unlimited}},
        {{0x01, 0x01, 0xAA, 0x20, 0x02, 0x02, 0x00}, {1, 1, 2, 7}},
        {{0x01, 0x01, 0xAA, 0x20, 0x02, 0x02, 0x00}, {1, 1, 3, 4}},
        {{0x01, 0x00, 0xF0, 0x00, 0x01, 0x00}, {1, 1, unlimited, unlimited}},
        {{0x20, 0x02, 0xF2, 0x00}, {1, 1, unlimited, unlimited}},
        {{0x20, 0x02, 0x21, 0x00}, {2, 1, 1, unlimited}},
    };
    std::map<opentlv_result_t, size_t> seen;
    size_t injected = 0;
    for (const auto &example : examples) {
        SCOPED_TRACE(import_model::hex(example.input.data(), example.input.size()));
        compare_parse(example.input, one_byte, example.limit, seen, injected);
    }
    // Every example that allocates a node is also refused that node.
    EXPECT_NE(0U, seen[OPENTLV_ERR_ALLOCATION]);
}

// A random event for the builder. Its bytes are kept until the test ends.
opentlv_event_t random_event(generator &g, const opentlv_fixed_format_t &format,
                             std::deque<bytes> &kept)
{
    const size_t depth = g.below(9), offset = g.below(1000);
    const size_t roll = g.below(100);
    if (roll < 25) {
        // The element of an END is a reader output, which the builder ignores.
        const bytes &junk = kept.emplace_back(1 + g.below(4), 0x7E);
        return {OPENTLV_EVENT_KIND_END,
                depth,
                offset,
                {{junk.data(), junk.size()}, {nullptr, g.below(5)}}};
    }
    opentlv_event_t event{
        roll < 55 ? OPENTLV_EVENT_KIND_BEGIN : OPENTLV_EVENT_KIND_ELEMENT, depth, offset, {}};
    if (roll < 27) {
        // Zero is not an event. The C++ enum holds no other non-enumerator value.
        event.kind = static_cast<opentlv_event_kind_t>(0);
    }
    const bool begin = event.kind == OPENTLV_EVENT_KIND_BEGIN;
    size_t width = format.identifier.size;
    if (g.chance(5)) {
        width = g.chance(50) ? width + 1 : width - 1;
    }
    bytes &tag = kept.emplace_back(std::max<size_t>(width, 1), 0x00);
    for (auto &byte : tag) {
        byte = static_cast<uint8_t>(g.next());
    }
    // A BEGIN usually has a constructed tag and an ELEMENT a primitive one.
    const bool constructed = begin == g.chance(85);
    tag[0] = static_cast<uint8_t>(constructed ? 0x20 | g.below(16) : 0x01 + g.below(15));
    if (g.chance(5)) {
        tag[0] = static_cast<uint8_t>(document_model::rejected + g.below(3));
    }
    event.element.tag = {g.chance(3) ? nullptr : tag.data(), width};
    if (begin) {
        // The value of a BEGIN is a reader output, which the builder ignores.
        event.element.value = {g.chance(50) ? nullptr : tag.data(), g.below(300)};
        return event;
    }
    const size_t size = g.chance(70) ? g.below(5) : g.chance(70) ? g.below(60) : 240 + g.below(30);
    bytes &payload = kept.emplace_back(size, 0x00);
    for (auto &byte : payload) {
        byte = static_cast<uint8_t>(g.next());
    }
    event.element.value = {g.chance(3) || size == 0 ? nullptr : payload.data(), size};
    return event;
}

// Pass the same random events to the implementation and the model. Before
// some events, the allocator refuses the next request. Finish at random, and
// at the end close every open node and finish.
void compare_builder(uint64_t seed, std::map<opentlv_result_t, size_t> &seen, size_t &injected)
{
    const size_t depths[] = {0, 1, 2, 4, unlimited};
    const size_t node_limits[] = {0, 1, 3, 8, 40, unlimited};
    const size_t sizes[] = {0, 8, 40, 300, unlimited};
    generator g(seed);
    const auto &format = formats[g.below(4)];
    const size_t depth = depths[g.below(5)], nodes = node_limits[g.below(6)],
                 size = sizes[g.below(5)];
    import_model::builder model(format, depth, nodes, size);
    heap storage;
    const opentlv_allocator_t allocator = storage.allocator();
    size_t calls = 0;
    const opentlv_document_options_t options{
        format, {document_model::classify, &calls}, &allocator, depth, nodes, size, 0};
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
    opentlv_document_t *published = nullptr;
    std::deque<bytes> kept;
    const auto finish = [&]() {
        opentlv_document_t *document = unchanged_document();
        const auto expected = model.finish();
        EXPECT_EQ(expected, opentlv_document_builder_finish(builder, &document));
        if (expected == OPENTLV_OK) {
            published = document;
        } else {
            EXPECT_EQ(unchanged_document(), document);
        }
    };
    for (size_t i = 0; i < 80 && !::testing::Test::HasFailure(); ++i) {
        SCOPED_TRACE(i);
        const auto event = random_event(g, format, kept);
        const bool refuse = g.chance(10);
        if (refuse) {
            storage.fail_at = storage.requests;
        }
        const auto expected = model.add(event, refuse);
        const auto result = opentlv_document_builder_add(builder, &event);
        storage.fail_at = SIZE_MAX;
        EXPECT_EQ(expected, result);
        EXPECT_EQ(model.classifications(), calls);
        ++seen[result];
        injected += storage.failures;
        storage.failures = 0;
        if (g.chance(4)) {
            finish();
        }
    }
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    while (!model.finished() && model.open() != none) {
        EXPECT_EQ(model.add(end), opentlv_document_builder_add(builder, &end));
    }
    if (!model.finished()) {
        finish();
    }
    opentlv_document_builder_destroy(builder);
    ASSERT_NE(nullptr, published);
    expect_published(published, model.tree(), format, nullptr);
    opentlv_document_destroy(published);
    EXPECT_TRUE(storage.live.empty());
}

TEST(DocumentImport, BuildsLikeTheModelFromRandomEvents)
{
    std::map<opentlv_result_t, size_t> seen;
    size_t injected = 0;
    for (uint64_t seed = 1; seed <= 300 && !HasFailure(); ++seed) {
        compare_builder(seed, seen, injected);
        if (HasFailure()) {
            ADD_FAILURE() << "The failures above come from seed " << seed << '.';
        }
    }
    // The events reach every documented outcome of an add.
    for (const auto result :
         {OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG, OPENTLV_ERR_INVALID_TAG_SIZE,
          OPENTLV_ERR_INVALID_LENGTH, OPENTLV_ERR_NESTING, OPENTLV_ERR_DEPTH, OPENTLV_ERR_LIMIT,
          OPENTLV_ERR_ALLOCATION}) {
        EXPECT_NE(0U, seen[result]) << opentlv_result_string(result);
    }
    EXPECT_LT(100U, injected);
}

// Read each chunk after the bytes kept from the previous one with the real
// Tree Reader, as docs/document-import.md describes, and pass its events to
// a builder. Return the builder's result and the published tree, which holds
// only the complete roots when the stream ends inside a root.
struct resumed {
    opentlv_result_t result;
    std::string tree;
    size_t kept;       // Bytes of a root that never completed.
    size_t read;       // Classifier calls made by the readers.
    size_t classified; // Classifier calls made by the builder.
};

resumed resume(const bytes &input, const std::vector<size_t> &cuts, size_t capacity)
{
    heap storage;
    const opentlv_allocator_t allocator = storage.allocator();
    size_t read = 0, classified = 0;
    const opentlv_classifier_t reading{document_model::classify, &read};
    const opentlv_document_options_t options{one_byte,   {document_model::classify, &classified},
                                             &allocator, capacity,
                                             unlimited,  unlimited,
                                             0};
    opentlv_document_builder_t *builder = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
    std::vector<opentlv_frame_t> frames(capacity);
    bytes buffer;
    size_t start = 0;
    resumed out{OPENTLV_OK, "", 0, 0, 0};
    for (size_t chunk = 0; chunk <= cuts.size() && out.result == OPENTLV_OK; ++chunk) {
        const size_t end = chunk < cuts.size() ? cuts[chunk] : input.size();
        buffer.insert(buffer.end(), input.begin() + static_cast<std::ptrdiff_t>(start),
                      input.begin() + static_cast<std::ptrdiff_t>(end));
        start = end;
        opentlv_tree_reader_t reader{};
        opentlv_result_t result =
            opentlv_tree_reader_init(&reader, buffer.data(), buffer.size(), &options.format,
                                     &reading, frames.data(), frames.size());
        opentlv_event_t event{};
        while (result == OPENTLV_OK &&
               (result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK) {
            result = opentlv_document_builder_add(builder, &event);
        }
        if (result != OPENTLV_END && result != OPENTLV_ERR_TRUNCATED) {
            // Final: the open root cannot be published.
            opentlv_document_t *document = unchanged_document();
            EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(builder, &document));
            out.result = result;
            continue;
        }
        buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(reader.pos));
    }
    if (out.result == OPENTLV_OK) {
        // Finishing publishes every complete root and nothing else.
        opentlv_document_t *document = nullptr;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &document));
        out.tree = import_model::describe(document_events(document));
        out.result = buffer.empty() ? OPENTLV_OK : OPENTLV_ERR_TRUNCATED;
        opentlv_document_destroy(document);
    }
    opentlv_document_builder_destroy(builder);
    EXPECT_TRUE(storage.live.empty());
    out.kept = buffer.size();
    out.read = read;
    out.classified = classified;
    return out;
}

TEST(DocumentImport, ResumesRootsAcrossBuffersWithTheTreeReader)
{
    // The documented roots, then 01 = CC DD and 22 holding 23 holding 03.
    bytes stream = documented;
    stream.insert(stream.end(), {0x01, 0x02, 0xCC, 0xDD, 0x22, 0x04, 0x23, 0x02, 0x03, 0x00});
    heap storage;
    const opentlv_allocator_t allocator = storage.allocator();
    size_t calls = 0;
    const opentlv_document_options_t options{
        one_byte, {document_model::classify, &calls}, &allocator, 2, unlimited, unlimited, 0};
    opentlv_frame_t frames[2];
    opentlv_document_t *whole = nullptr;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse(&options, stream.data(), stream.size(), frames, 2, &whole));
    const auto expected = import_model::describe(document_events(whole));
    EXPECT_EQ("20[01=AA 21[]] 02= 01=CCDD 22[23[03=]]", expected);
    opentlv_document_destroy(whole);

    // Every split into two or three chunks gives the whole-input document.
    // The readers classify each of the eight elements once, even when a root
    // is framed again, and the builder classifies each event it adds once.
    for (size_t first = 0; first <= stream.size(); ++first) {
        for (size_t second = first; second <= stream.size(); ++second) {
            SCOPED_TRACE(testing::Message() << "cuts " << first << ", " << second);
            const auto run = resume(stream, {first, second}, 2);
            ASSERT_EQ(OPENTLV_OK, run.result);
            EXPECT_EQ(expected, run.tree);
            EXPECT_EQ(8U, run.read);
            EXPECT_EQ(8U, run.classified);
        }
    }

    // A stream that ends inside a root keeps its bytes, and finishing
    // publishes the complete roots alone.
    const bytes cut(stream.begin(), stream.end() - 1);
    for (size_t first = 0; first <= cut.size(); ++first) {
        SCOPED_TRACE(first);
        const auto run = resume(cut, {first}, 2);
        EXPECT_EQ(OPENTLV_ERR_TRUNCATED, run.result);
        EXPECT_EQ(5U, run.kept);
        EXPECT_EQ("20[01=AA 21[]] 02= 01=CCDD", run.tree);
    }

    // A child beyond its parent is final, and destroying the builder
    // releases the open root.
    bytes malformed = documented;
    malformed.insert(malformed.end(), {0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB});
    for (size_t first = 0; first <= malformed.size(); ++first) {
        SCOPED_TRACE(first);
        EXPECT_EQ(OPENTLV_ERR_NESTING, resume(malformed, {first}, 2).result);
    }
}

// Every node's recorded location in wire order, as offset+size. The walk
// does not recurse.
std::vector<std::string> node_locations(const opentlv_document_t *document)
{
    std::vector<std::string> out;
    const opentlv_document_node_t *node = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, nullptr, &node));
    while (node) {
        opentlv_document_source_location_t location{};
        EXPECT_EQ(OPENTLV_OK, opentlv_document_source_location(document, node, &location));
        out.push_back(std::to_string(location.offset) + '+' + std::to_string(location.size));
        const opentlv_document_node_t *step = nullptr;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, node, &step));
        while (!step && node) {
            EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &step));
            if (!step) {
                EXPECT_EQ(OPENTLV_OK, opentlv_document_parent(document, node, &node));
            }
        }
        node = step;
    }
    return out;
}

// Import input in two buffers split at cut with the Tree Reader and a
// builder, as in the chunked recipe. Each event's offset is moved from its
// buffer to the stream by adding the bytes consumed before that buffer.
opentlv_result_t build_located(const bytes &input, size_t cut, const opentlv_fixed_format_t &format,
                               size_t capacity, opentlv_document_t **document)
{
    size_t calls = 0;
    const opentlv_classifier_t classifier{document_model::classify, &calls};
    const opentlv_document_options_t options{format,
                                             classifier,
                                             nullptr,
                                             unlimited,
                                             unlimited,
                                             unlimited,
                                             OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
    opentlv_document_builder_t *builder = nullptr;
    opentlv_result_t result = opentlv_document_builder_create(&options, &builder);
    std::vector<opentlv_frame_t> frames(capacity);
    bytes buffer;
    size_t consumed = 0;
    for (const auto &chunk : {std::make_pair(size_t{0}, cut), std::make_pair(cut, input.size())}) {
        if (result != OPENTLV_OK) {
            break;
        }
        buffer.insert(buffer.end(), input.begin() + static_cast<std::ptrdiff_t>(chunk.first),
                      input.begin() + static_cast<std::ptrdiff_t>(chunk.second));
        opentlv_tree_reader_t reader;
        opentlv_event_t event;
        result = opentlv_tree_reader_init(&reader, buffer.empty() ? nullptr : buffer.data(),
                                          buffer.size(), &format, &classifier, frames.data(),
                                          frames.size());
        while (result == OPENTLV_OK &&
               (result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK) {
            event.offset += consumed;
            result = opentlv_document_builder_add(builder, &event);
        }
        if (result == OPENTLV_END || result == OPENTLV_ERR_TRUNCATED) {
            consumed += reader.pos;
            buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(reader.pos));
            result = OPENTLV_OK;
        }
    }
    if (result == OPENTLV_OK) {
        result = buffer.empty() ? opentlv_document_builder_finish(builder, document)
                                : OPENTLV_ERR_TRUNCATED;
    }
    opentlv_document_builder_destroy(builder);
    return result;
}

TEST(DocumentImport, LocatesEveryParsedAndBuiltNodeAtItsReferenceReaderExtent)
{
    constexpr size_t capacity = 4;
    size_t located = 0;
    for (uint64_t seed = 1; seed <= 300 && !HasFailure(); ++seed) {
        SCOPED_TRACE(testing::Message() << "seed " << seed);
        generator g(seed);
        const auto &format = formats[g.below(4)];
        const bytes input = random_input(g, format);
        size_t calls = 0;
        const opentlv_classifier_t counted{document_model::classify, &calls};
        const auto trace = structure_model::read(input, format, counted, capacity);
        // The reference reader's extent of each BEGIN or ELEMENT.
        std::vector<std::string> expected;
        for (const auto &event : trace.events) {
            if (event.kind != OPENTLV_EVENT_KIND_END) {
                const size_t size = structure_model::header_size(format) +
                                    static_cast<size_t>(event.element.value.size);
                expected.push_back(std::to_string(event.offset) + '+' + std::to_string(size));
            }
        }

        const opentlv_document_options_t options{format,
                                                 counted,
                                                 nullptr,
                                                 unlimited,
                                                 unlimited,
                                                 unlimited,
                                                 OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
        std::vector<opentlv_frame_t> frames(capacity);
        opentlv_document_t *parsed = nullptr;
        const auto result =
            opentlv_document_parse(&options, input.empty() ? nullptr : input.data(), input.size(),
                                   frames.data(), frames.size(), &parsed);
        const std::unique_ptr<opentlv_document_t, decltype(&opentlv_document_destroy)> owned(
            parsed, opentlv_document_destroy);
        if (trace.result != OPENTLV_END) {
            EXPECT_NE(OPENTLV_OK, result);
            continue;
        }
        ASSERT_EQ(OPENTLV_OK, result);
        EXPECT_EQ(expected, node_locations(parsed));
        located += expected.size();

        // A random split gives the whole input's locations in stream coordinates.
        const size_t cut = g.below(input.size() + 1);
        SCOPED_TRACE(testing::Message() << "cut " << cut);
        opentlv_document_t *built = nullptr;
        ASSERT_EQ(OPENTLV_OK, build_located(input, cut, format, capacity, &built));
        EXPECT_EQ(expected, node_locations(built));
        opentlv_document_destroy(built);
    }
    EXPECT_LT(500U, located);
}

TEST(DocumentImport, MaterializesOnlyTheSelectedTreeReaderElement)
{
    const auto &format = formats[1];
    // The first child has an incomplete nested tag. The following root would
    // fail classification. Neither belongs to the selected element.
    bytes input{0x24, 0x01, 0x0E, 0x00, 0x21, 0x00, 0x01, 0x00, 0xFF, 0x22, 0x02,
                0x05, 0x00, 0x01, 0x03, 0x01, 0x00, 0xAA, 0xF0, 0x00, 0x00, 0x00};
    opentlv_frame_t source_frames[2]{};
    std::string read_tags;
    const opentlv_classifier_t source_classifier{record, &read_tags};
    opentlv_tree_reader_t reader{};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&reader, input.data(), input.size(), &format,
                                                   &source_classifier, source_frames, 2));
    opentlv_event_t event{};
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
    ASSERT_EQ(OPENTLV_EVENT_KIND_BEGIN, event.kind);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_skip(&reader));
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
    ASSERT_EQ(OPENTLV_EVENT_KIND_END, event.kind);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
    ASSERT_EQ(OPENTLV_EVENT_KIND_BEGIN, event.kind);
    ASSERT_EQ(1U, event.depth);

    std::string imported_tags;
    const opentlv_document_options_t options{format, {record, &imported_tags}, nullptr, 1, 3, 14,
                                             0};
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));
    const std::unique_ptr<opentlv_document_t, decltype(&opentlv_document_destroy)> owned(
        document, opentlv_document_destroy);
    size_t header_size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_fixed_format_header_size(&format, &header_size));
    const auto span = [&](const opentlv_event_t &selected) {
        return header_size + static_cast<size_t>(selected.element.value.size);
    };
    opentlv_frame_t import_frame{};
    const opentlv_document_node_t *root = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_subtree(document, nullptr, nullptr,
                                                          input.data() + event.offset, span(event),
                                                          &import_frame, 1, &root));
    ASSERT_NE(nullptr, root);
    ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
    ASSERT_EQ(OPENTLV_EVENT_KIND_ELEMENT, event.kind);
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_insert_subtree(document, nullptr, root, input.data() + event.offset,
                                              span(event), nullptr, 0, nullptr));
    EXPECT_EQ("2401 2100 2202 0103", read_tags);
    EXPECT_EQ("2202 0103 0103", imported_tags);
    std::fill(input.begin(), input.end(), 0);
    EXPECT_EQ("0103=AA 2202[0103=AA]", import_model::describe(document_events(document)));
    uint64_t revision = 0;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &revision));
    EXPECT_EQ(2U, revision);
}

} // namespace
