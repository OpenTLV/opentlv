#include "import_model.hpp"

#include <opentlv/io/reader/tree_reader.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using document_model::none;
using import_model::bytes;

constexpr size_t unlimited = SIZE_MAX;

const tlv_fixed_format_t one_byte{{1}, {1, TLV_BYTE_ORDER_BIG_ENDIAN}};

// The Document model's policy: tags 20 to 2F are constructed, F0 to F2
// misbehave and every other tag is primitive. The context counts the calls.
size_t classified = 0;
const tlv_classifier_t policy{document_model::classify, &classified};

// Root 20 holds 01 = AA and an empty 21, and root 02 is empty.
const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

std::string hex(const bytes &data)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    for (const uint8_t byte : data) {
        out += digits[byte >> 4];
        out += digits[byte & 0x0F];
    }
    return out;
}

// The tree in wire order: a primitive is tag=payload and a constructed node
// lists its children in brackets, so the documented input is "20[01=AA 21[]] 02=".
std::string describe(const document_model::model &tree)
{
    std::string out;
    bool separate = false;
    for (const tlv_event_t &event : import_model::events(tree)) {
        if (event.kind == TLV_EVENT_END) {
            out += ']';
            separate = true;
            continue;
        }
        const tlv_element_t &element = event.element;
        out += separate ? " " : "";
        out += hex(bytes(element.tag.data, element.tag.data + element.tag.size));
        if (event.kind == TLV_EVENT_BEGIN) {
            out += '[';
            separate = false;
        } else {
            const uint8_t *payload = element.value.data;
            out += '=' + hex(bytes(payload, payload + static_cast<size_t>(element.value.size)));
            separate = true;
        }
    }
    return out;
}

// The policy's answers, recording each tag in the order it is classified.
tlv_result_t record(void *context, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    auto &tags = *static_cast<std::string *>(context);
    tags += (tags.empty() ? "" : " ") + hex(bytes(tag->data, tag->data + tag->size));
    size_t calls = 0;
    return document_model::classify(&calls, tag, kind);
}

import_model::parse_result parse(const bytes &input, size_t capacity, size_t max_depth,
                                 size_t max_nodes, size_t max_size, size_t refused = none)
{
    return import_model::parse(input, one_byte, policy, capacity, max_depth, max_nodes, max_size,
                               refused);
}

// A parsed document encodes as its input.
void expect_encodes(const document_model::model &tree, const tlv_fixed_format_t &format,
                    const bytes &input)
{
    const auto encoded = import_model::encode(tree, format, policy);
    EXPECT_EQ(TLV_OK, encoded.result);
    EXPECT_EQ(hex(input), hex(encoded.bytes));
    EXPECT_EQ(input.size(), tree.encoded_size());
}

tlv_event_t event(tlv_event_kind_t kind, const bytes &tag, const bytes &payload = {})
{
    return {kind, 0, 0, {{tag.data(), tag.size()}, {payload.data(), payload.size()}}};
}

// The real Tree Reader reads each chunk after the bytes kept from the
// previous one, as docs/document-import.md describes, and the builder model
// takes its events.
struct resumed {
    tlv_result_t result;
    import_model::builder built;
    bytes kept;      // Bytes of a root that never completed.
    size_t calls;    // Classifier calls made by the readers.
    size_t buffered; // The most bytes buffered at once.
};

resumed resume(const bytes &input, const std::vector<size_t> &cuts, size_t capacity)
{
    import_model::builder built(one_byte, capacity, unlimited, unlimited);
    std::vector<tlv_frame_t> frames(capacity);
    size_t calls = 0;
    const tlv_classifier_t counted{document_model::classify, &calls};
    bytes buffer;
    size_t buffered = 0;
    size_t start = 0;
    for (size_t chunk = 0; chunk <= cuts.size(); ++chunk) {
        const size_t end = chunk < cuts.size() ? cuts[chunk] : input.size();
        buffer.insert(buffer.end(), input.begin() + static_cast<std::ptrdiff_t>(start),
                      input.begin() + static_cast<std::ptrdiff_t>(end));
        start = end;
        buffered = std::max(buffered, buffer.size());
        tlv_tree_reader_t reader{};
        tlv_result_t result = tlv_tree_reader_init(&reader, buffer.data(), buffer.size(), &one_byte,
                                                   &counted, frames.data(), frames.size());
        tlv_event_t next{};
        while (result == TLV_OK && (result = tlv_tree_reader_next(&reader, &next)) == TLV_OK) {
            result = built.add(next);
        }
        if (result != TLV_END && result != TLV_ERR_TRUNCATED) {
            return {result, built, buffer, calls, buffered};
        }
        // Truncation stops before an incomplete root, with nothing open.
        EXPECT_EQ(0U, reader.depth);
        EXPECT_EQ(none, built.open());
        buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(reader.pos));
    }
    const tlv_result_t result = buffer.empty() ? built.finish() : TLV_ERR_TRUNCATED;
    return {result, built, buffer, calls, buffered};
}

} // namespace

TEST(ImportModel, ParsesTheDocumentedExampleInWireOrder)
{
    const auto parsed = parse(documented, 2, 2, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, parsed.result);
    EXPECT_EQ(6U, parsed.accepted);
    EXPECT_TRUE(parsed.built.finished());
    EXPECT_EQ("20[01=AA 21[]] 02=", describe(parsed.built.tree()));
    EXPECT_EQ(4U, parsed.built.tree().live_nodes());
    expect_encodes(parsed.built.tree(), one_byte, documented);

    // Building is not editing: the document starts at revision 0, and its
    // first edit makes it 1.
    auto edited = parsed.built.tree();
    EXPECT_EQ(0U, edited.revision());
    edited.insert(none, none, {0x03}, {});
    EXPECT_EQ(1U, edited.revision());
}

TEST(ImportModel, ParsesEmptyInputIntoAnEmptyDocument)
{
    // No workspace and zero limits still admit an empty document.
    const auto parsed = parse({}, 0, 0, 0, 0);
    ASSERT_EQ(TLV_OK, parsed.result);
    EXPECT_EQ(0U, parsed.accepted);
    EXPECT_EQ("", describe(parsed.built.tree()));
    EXPECT_EQ(0U, parsed.built.tree().live_nodes());
    EXPECT_EQ(0U, parsed.built.tree().revision());
}

TEST(ImportModel, KeepsRootsChildrenAndDuplicateTagsInWireOrder)
{
    const bytes input{0x01, 0x01, 0xAA, 0x20, 0x07, 0x01, 0x00, 0x01,
                      0x01, 0xBB, 0x22, 0x00, 0x01, 0x01, 0xCC};
    // The empty 22 inside 20 needs a second frame.
    const auto parsed = parse(input, 2, 2, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, parsed.result);
    EXPECT_EQ("01=AA 20[01= 01=BB 22[]] 01=CC", describe(parsed.built.tree()));
    expect_encodes(parsed.built.tree(), one_byte, input);

    // A primitive payload stays opaque, even when it looks like elements.
    const bytes opaque{0x01, 0x04, 0x20, 0x02, 0x02, 0x00};
    const auto flat = parse(opaque, 0, 0, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, flat.result);
    EXPECT_EQ("01=20020200", describe(flat.built.tree()));
}

TEST(ImportModel, ParsesWiderTagsAndLengthsInEitherByteOrder)
{
    // Root 2000 holds 0102 = AB CD, with two-byte little-endian lengths.
    const tlv_fixed_format_t little{{2}, {2, TLV_BYTE_ORDER_LITTLE_ENDIAN}};
    const bytes two{0x20, 0x00, 0x06, 0x00, 0x01, 0x02, 0x02, 0x00, 0xAB, 0xCD};
    auto parsed = import_model::parse(two, little, policy, 1, 1, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, parsed.result);
    EXPECT_EQ("2000[0102=ABCD]", describe(parsed.built.tree()));
    expect_encodes(parsed.built.tree(), little, two);

    // An empty 210000 and 010203 = EE, with four-byte big-endian lengths.
    const tlv_fixed_format_t big{{3}, {4, TLV_BYTE_ORDER_BIG_ENDIAN}};
    const bytes three{0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
                      0x02, 0x03, 0x00, 0x00, 0x00, 0x01, 0xEE};
    parsed = import_model::parse(three, big, policy, 1, 1, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, parsed.result);
    EXPECT_EQ("210000[] 010203=EE", describe(parsed.built.tree()));
    expect_encodes(parsed.built.tree(), big, three);
}

TEST(ImportModel, PublishesNoDocumentForTruncatedOrNestedInput)
{
    struct failure {
        bytes input;
        tlv_result_t result;
        size_t accepted;
    };
    const failure failures[] = {
        // Root 02 is complete, but root 20 declares five bytes and three follow.
        {{0x02, 0x00, 0x20, 0x05, 0x01, 0x01, 0xAA}, TLV_ERR_TRUNCATED, 1},
        // A header cut after the tag.
        {{0x02}, TLV_ERR_TRUNCATED, 0},
        // Child 01 declares two bytes, but its parent holds one more.
        {{0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB}, TLV_ERR_NESTING, 1},
        // The second child of 20 has a tag and no length inside the parent.
        {{0x20, 0x03, 0x01, 0x00, 0x02, 0x00}, TLV_ERR_NESTING, 2},
    };
    for (const auto &expected : failures) {
        SCOPED_TRACE(hex(expected.input));
        const auto parsed = parse(expected.input, 2, 2, unlimited, unlimited);
        EXPECT_EQ(expected.result, parsed.result);
        EXPECT_EQ(expected.accepted, parsed.accepted);
        EXPECT_FALSE(parsed.built.finished());
    }
}

TEST(ImportModel, LimitsDepthByTheWorkspaceAndByMaxDepth)
{
    // Constructed 20, 21 and 22 at depths 0, 1 and 2.
    const bytes chain{0x20, 0x04, 0x21, 0x02, 0x22, 0x00};
    auto parsed = parse(chain, 3, 3, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, parsed.result);
    EXPECT_EQ("20[21[22[]]]", describe(parsed.built.tree()));

    // The reader stops at 22 with two frames, and the builder with max_depth 2.
    parsed = parse(chain, 2, 3, unlimited, unlimited);
    EXPECT_EQ(TLV_ERR_DEPTH, parsed.result);
    EXPECT_EQ(2U, parsed.accepted);
    parsed = parse(chain, 3, 2, unlimited, unlimited);
    EXPECT_EQ(TLV_ERR_DEPTH, parsed.result);
    EXPECT_EQ(2U, parsed.accepted);

    // An unlimited max_depth leaves the workspace as the only bound.
    EXPECT_EQ(TLV_OK, parse(chain, 3, unlimited, unlimited, unlimited).result);
    EXPECT_EQ(TLV_ERR_DEPTH, parse(chain, 2, unlimited, unlimited, unlimited).result);

    // A primitive child of the deepest open element, and flat input without frames.
    EXPECT_EQ(TLV_OK, parse({0x20, 0x02, 0x01, 0x00}, 1, 1, unlimited, unlimited).result);
    EXPECT_EQ(TLV_OK, parse({0x01, 0x00, 0x02, 0x00}, 0, 0, unlimited, unlimited).result);
    EXPECT_EQ(TLV_ERR_DEPTH, parse({0x01, 0x00, 0x20, 0x00}, 0, 1, unlimited, unlimited).result);
}

TEST(ImportModel, StopsAtTheFirstElementPastTheNodeOrSizeLimit)
{
    // 01 = AA ends at byte 3, the header of 20 at byte 5 and 02 at byte 7.
    const bytes input{0x01, 0x01, 0xAA, 0x20, 0x02, 0x02, 0x00};
    struct limit {
        size_t max_nodes;
        size_t max_size;
        tlv_result_t result;
        size_t accepted;
    };
    const limit limits[] = {
        {3, 7, TLV_OK, 4},        {2, 7, TLV_ERR_LIMIT, 2},
        {0, 7, TLV_ERR_LIMIT, 0}, {3, 6, TLV_ERR_LIMIT, 2},
        {3, 5, TLV_ERR_LIMIT, 2}, {3, 4, TLV_ERR_LIMIT, 1},
        {3, 3, TLV_ERR_LIMIT, 1}, {3, 2, TLV_ERR_LIMIT, 0},
        {3, 0, TLV_ERR_LIMIT, 0}, {unlimited, unlimited, TLV_OK, 4},
    };
    for (const auto &expected : limits) {
        SCOPED_TRACE(testing::Message()
                     << expected.max_nodes << " nodes, " << expected.max_size << " bytes");
        const auto parsed = parse(input, 1, 1, expected.max_nodes, expected.max_size);
        EXPECT_EQ(expected.result, parsed.result);
        EXPECT_EQ(expected.accepted, parsed.accepted);
    }
}

TEST(ImportModel, ChecksEachElementInTheDocumentedOrder)
{
    // An earlier element's limit wins over a later element's framing.
    EXPECT_EQ(TLV_ERR_LIMIT, parse({0x01, 0x01, 0xAA, 0x02, 0x05}, 1, 1, 0, unlimited).result);
    // Framing precedes the limit of the same element.
    auto parsed = parse({0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB}, 1, 1, 1, unlimited);
    EXPECT_EQ(TLV_ERR_NESTING, parsed.result);
    EXPECT_EQ(1U, parsed.accepted);
    // Classification precedes depth and limits. F0 makes the policy return
    // TLV_ERR_NESTING for a well-framed element.
    EXPECT_EQ(TLV_ERR_NESTING, parse({0xF0, 0x00}, 0, 0, 0, 0).result);
    // Depth precedes the node limit.
    EXPECT_EQ(TLV_ERR_DEPTH, parse({0x20, 0x02, 0x21, 0x00}, 2, 1, 1, unlimited).result);
}

TEST(ImportModel, ClassifiesEachElementOnceAndNothingAfterTheFailure)
{
    const bytes rejected{0x01, 0x00, 0xF0, 0x00, 0x01, 0x00};
    const bytes ends{0x01, 0x00, 0xF1, 0x00, 0x01, 0x00};
    // Child 01 declares two bytes, but its parent holds one more.
    const bytes beyond{0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB};
    const bytes truncated{0x02, 0x00, 0x20, 0x05, 0x01};
    // A third constructed level, and a root after it.
    const bytes deep{0x20, 0x04, 0x21, 0x02, 0x22, 0x00, 0x01, 0x00};
    struct expectation {
        const char *name;
        bytes input;
        size_t max_nodes;
        size_t max_size;
        size_t refused;
        tlv_result_t result;
        const char *tags; // In the order the classifier sees them.
    };
    const expectation expectations[] = {
        {"success", documented, unlimited, unlimited, none, TLV_OK, "20 01 21 02"},
        {"node limit", documented, 0, unlimited, none, TLV_ERR_LIMIT, "20"},
        // 20 and 01 = AA need five bytes.
        {"size limit", documented, unlimited, 4, none, TLV_ERR_LIMIT, "20 01"},
        {"refused node", documented, unlimited, unlimited, 1, TLV_ERR_ALLOCATION, "20 01"},
        {"refused record", documented, unlimited, unlimited, import_model::record,
         TLV_ERR_ALLOCATION, ""},
        {"classifier failure", rejected, unlimited, unlimited, none, TLV_ERR_NESTING, "01 F0"},
        {"classifier end", ends, unlimited, unlimited, none, TLV_ERR_INVALID_ARG, "01 F1"},
        // Framing fails before the child is classified.
        {"child beyond its parent", beyond, unlimited, unlimited, none, TLV_ERR_NESTING, "20"},
        {"truncated root", truncated, unlimited, unlimited, none, TLV_ERR_TRUNCATED, "02"},
        // 22 is classified, then needs a third frame.
        {"depth", deep, unlimited, unlimited, none, TLV_ERR_DEPTH, "20 21 22"},
    };
    for (const auto &expected : expectations) {
        SCOPED_TRACE(expected.name);
        std::string tags;
        const tlv_classifier_t recorded{record, &tags};
        const auto parsed =
            import_model::parse(expected.input, one_byte, recorded, 2, 2, expected.max_nodes,
                                expected.max_size, expected.refused);
        EXPECT_EQ(expected.result, parsed.result);
        EXPECT_EQ(expected.tags, tags);
    }
}

TEST(ImportModel, ReturnsClassifierResultsUnchanged)
{
    struct failure {
        bytes input;
        tlv_result_t result;
        size_t accepted;
    };
    const failure failures[] = {
        {{0x01, 0x00, 0xF0, 0x00, 0x01, 0x00}, TLV_ERR_NESTING, 1},
        {{0x20, 0x02, 0xF0, 0x00}, TLV_ERR_NESTING, 1},
        // TLV_END and a missing kind become TLV_ERR_INVALID_ARG.
        {{0xF1, 0x00}, TLV_ERR_INVALID_ARG, 0},
        {{0x20, 0x02, 0xF2, 0x00}, TLV_ERR_INVALID_ARG, 1},
    };
    for (const auto &expected : failures) {
        SCOPED_TRACE(hex(expected.input));
        const auto parsed = parse(expected.input, 1, 1, unlimited, unlimited);
        EXPECT_EQ(expected.result, parsed.result);
        EXPECT_EQ(expected.accepted, parsed.accepted);
    }
}

TEST(ImportModel, ReportsAllocationFailureOnlyAfterEveryOtherCheck)
{
    // The record is allocated before the input is read.
    EXPECT_EQ(TLV_ERR_ALLOCATION,
              parse(documented, 2, 2, unlimited, unlimited, import_model::record).result);
    EXPECT_EQ(TLV_ERR_ALLOCATION,
              parse({0x20, 0x09}, 2, 2, unlimited, unlimited, import_model::record).result);
    EXPECT_EQ(TLV_ERR_ALLOCATION, parse({}, 0, 0, 0, 0, import_model::record).result);

    // Events 0 to 2 and 5 add nodes. The two END events allocate nothing.
    for (size_t refused = 0; refused < 6; ++refused) {
        SCOPED_TRACE(refused);
        const auto parsed = parse(documented, 2, 2, unlimited, unlimited, refused);
        const bool end = refused == 3 || refused == 4;
        EXPECT_EQ(end ? TLV_OK : TLV_ERR_ALLOCATION, parsed.result);
        EXPECT_EQ(end ? size_t{6} : refused, parsed.accepted);
    }

    // Limits and classification precede the allocation of the same node.
    EXPECT_EQ(TLV_ERR_LIMIT, parse(documented, 2, 2, 1, unlimited, 1).result);
    EXPECT_EQ(TLV_ERR_INVALID_ARG, parse({0xF1, 0x00}, 0, 0, unlimited, unlimited, 0).result);
}

TEST(ImportModelBuilder, IgnoresTheReaderOutputsOfEachEvent)
{
    auto events = structure_model::read(documented, one_byte, policy, 2).events;
    const uint8_t stray = 0x7E;
    for (auto &published : events) {
        published.depth = 99;
        published.offset = 1234;
        if (published.kind == TLV_EVENT_BEGIN) {
            published.element.value = {nullptr, 77};
        } else if (published.kind == TLV_EVENT_END) {
            published.element = {{&stray, 5}, {nullptr, 3}};
        }
    }
    import_model::builder built(one_byte, 2, unlimited, unlimited);
    for (const auto &published : events) {
        EXPECT_EQ(TLV_OK, built.add(published));
    }
    ASSERT_EQ(TLV_OK, built.finish());
    EXPECT_EQ("20[01=AA 21[]] 02=", describe(built.tree()));
    // Each BEGIN and ELEMENT is classified once, and no END is.
    EXPECT_EQ(4U, built.classifications());
    EXPECT_EQ(0U, built.tree().revision());
}

TEST(ImportModelBuilder, RejectsInvalidEventsInTheDocumentedOrderWithoutChanges)
{
    const bytes parent{0x20}, child{0x01}, nested{0x21}, wide{0x01, 0x02};
    const bytes rejected{0xF0}, ends{0xF1}, unclassified{0xF2};
    const bytes large(254, 0xEE), too_long(256, 0xEE);
    const uint8_t loose = 0x01;
    struct failure {
        const char *name;
        tlv_event_t added;
        tlv_result_t result;
        bool classified; // Whether the event reaches the classifier.
    };
    const failure failures[] = {
        {"unknown kind", event(static_cast<tlv_event_kind_t>(0), child), TLV_ERR_INVALID_ARG,
         false},
        {"null tag",
         {TLV_EVENT_ELEMENT, 0, 0, {{nullptr, 1}, {nullptr, 0}}},
         TLV_ERR_NULL_ARG,
         false},
        {"wide tag", event(TLV_EVENT_ELEMENT, wide), TLV_ERR_INVALID_TAG_SIZE, false},
        {"wide BEGIN tag", event(TLV_EVENT_BEGIN, wide), TLV_ERR_INVALID_TAG_SIZE, false},
        {"null payload",
         {TLV_EVENT_ELEMENT, 0, 0, {{&loose, 1}, {nullptr, 1}}},
         TLV_ERR_NULL_ARG,
         false},
        {"payload beyond the length field", event(TLV_EVENT_ELEMENT, child, too_long),
         TLV_ERR_INVALID_LENGTH, false},
        {"rejected tag", event(TLV_EVENT_ELEMENT, rejected), TLV_ERR_NESTING, true},
        {"classifier end", event(TLV_EVENT_ELEMENT, ends), TLV_ERR_INVALID_ARG, true},
        {"no kind", event(TLV_EVENT_BEGIN, unclassified), TLV_ERR_INVALID_ARG, true},
        {"primitive BEGIN", event(TLV_EVENT_BEGIN, child), TLV_ERR_INVALID_ARG, true},
        {"constructed ELEMENT", event(TLV_EVENT_ELEMENT, nested), TLV_ERR_INVALID_ARG, true},
        {"BEGIN at max_depth", event(TLV_EVENT_BEGIN, nested), TLV_ERR_DEPTH, true},
        {"open root beyond the length field", event(TLV_EVENT_ELEMENT, child, large),
         TLV_ERR_INVALID_LENGTH, true},
    };
    for (const auto &expected : failures) {
        SCOPED_TRACE(expected.name);
        // One open root at max_depth 1, so a nested BEGIN exceeds the depth.
        import_model::builder built(one_byte, 1, unlimited, unlimited);
        ASSERT_EQ(TLV_OK, built.add(event(TLV_EVENT_BEGIN, parent)));
        ASSERT_EQ(TLV_OK, built.add(event(TLV_EVENT_ELEMENT, child, {0xAA})));
        const size_t open = built.open();
        EXPECT_EQ(expected.result, built.add(expected.added));
        EXPECT_EQ(expected.classified ? 3U : 2U, built.classifications());
        EXPECT_EQ(open, built.open());
        EXPECT_EQ("20[01=AA]", describe(built.tree()));
        EXPECT_EQ(2U, built.tree().live_nodes());
        // The builder stays usable after a failure.
        EXPECT_EQ(TLV_OK, built.add(event(TLV_EVENT_END, {})));
        EXPECT_EQ(TLV_OK, built.finish());
        EXPECT_EQ("20[01=AA]", describe(built.tree()));
    }

    // An END with nothing open, the node limit and a refused allocation.
    // Classification precedes the limit and the allocation, and an END never
    // reaches the classifier.
    import_model::builder built(one_byte, 1, 1, unlimited);
    EXPECT_EQ(TLV_ERR_INVALID_ARG, built.add(event(TLV_EVENT_END, {})));
    EXPECT_EQ(0U, built.classifications());
    EXPECT_EQ(TLV_ERR_ALLOCATION, built.add(event(TLV_EVENT_BEGIN, parent), true));
    EXPECT_EQ(1U, built.classifications());
    EXPECT_EQ(TLV_OK, built.add(event(TLV_EVENT_BEGIN, parent)));
    EXPECT_EQ(TLV_ERR_LIMIT, built.add(event(TLV_EVENT_ELEMENT, child), true));
    EXPECT_EQ(3U, built.classifications());
    EXPECT_EQ("20[]", describe(built.tree()));
    EXPECT_EQ(0U, built.tree().revision());
}

TEST(ImportModelBuilder, FinishesOnlyWhenNoNodeIsOpenAndOnlyOnce)
{
    // A builder without events publishes an empty document.
    import_model::builder empty(one_byte, 0, 0, 0);
    EXPECT_EQ(TLV_OK, empty.finish());
    EXPECT_EQ("", describe(empty.tree()));

    import_model::builder built(one_byte, 1, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, built.add(event(TLV_EVENT_BEGIN, {0x20})));
    EXPECT_EQ(TLV_ERR_INVALID_ARG, built.finish());
    EXPECT_FALSE(built.finished());
    ASSERT_EQ(TLV_OK, built.add(event(TLV_EVENT_END, {})));
    EXPECT_EQ(TLV_OK, built.finish());
    // A finished builder holds no document and accepts nothing more.
    EXPECT_EQ(TLV_ERR_INVALID_ARG, built.add(event(TLV_EVENT_ELEMENT, {0x01})));
    EXPECT_EQ(TLV_ERR_INVALID_ARG, built.add(event(TLV_EVENT_END, {})));
    EXPECT_EQ(TLV_ERR_INVALID_ARG, built.finish());
    EXPECT_EQ("20[]", describe(built.tree()));
}

TEST(ImportModelBuilder, ResumesRootsAcrossBuffersWithTheTreeReader)
{
    // The documented roots, then 01 = CC DD and 22 holding 23 holding 03.
    bytes stream = documented;
    stream.insert(stream.end(), {0x01, 0x02, 0xCC, 0xDD, 0x22, 0x04, 0x23, 0x02, 0x03, 0x00});
    const auto whole = parse(stream, 2, 2, unlimited, unlimited);
    ASSERT_EQ(TLV_OK, whole.result);
    const std::string expected = describe(whole.built.tree());
    EXPECT_EQ("20[01=AA 21[]] 02= 01=CCDD 22[23[03=]]", expected);

    // Every split into two or three chunks gives the same document. Each of
    // the eight elements is classified once, and the buffer never holds more
    // than the largest root plus a chunk.
    for (size_t first = 0; first <= stream.size(); ++first) {
        for (size_t second = first; second <= stream.size(); ++second) {
            SCOPED_TRACE(testing::Message() << "cuts " << first << ", " << second);
            const auto run = resume(stream, {first, second}, 2);
            ASSERT_EQ(TLV_OK, run.result);
            EXPECT_EQ(expected, describe(run.built.tree()));
            EXPECT_EQ(8U, run.calls);
            EXPECT_EQ(0U, run.built.tree().revision());
            const size_t chunk = std::max({first, second - first, stream.size() - second});
            EXPECT_LE(run.buffered, 7 + chunk);
            expect_encodes(run.built.tree(), one_byte, stream);
        }
    }

    // A stream that ends inside a root keeps its bytes. Only complete roots
    // were added, so finishing would publish them and nothing else.
    const bytes cut(stream.begin(), stream.end() - 1);
    for (size_t first = 0; first <= cut.size(); ++first) {
        SCOPED_TRACE(first);
        auto run = resume(cut, {first}, 2);
        EXPECT_EQ(TLV_ERR_TRUNCATED, run.result);
        EXPECT_EQ(5U, run.kept.size());
        EXPECT_EQ(none, run.built.open());
        EXPECT_EQ(TLV_OK, run.built.finish());
        EXPECT_EQ("20[01=AA 21[]] 02= 01=CCDD", describe(run.built.tree()));
    }

    // A child beyond its parent is final, and the open root cannot be published.
    bytes malformed = documented;
    malformed.insert(malformed.end(), {0x20, 0x03, 0x01, 0x02, 0xAA, 0xBB});
    for (size_t first = 0; first <= malformed.size(); ++first) {
        SCOPED_TRACE(first);
        auto run = resume(malformed, {first}, 2);
        EXPECT_EQ(TLV_ERR_NESTING, run.result);
        EXPECT_NE(none, run.built.open());
        EXPECT_EQ(TLV_ERR_INVALID_ARG, run.built.finish());
    }
}
