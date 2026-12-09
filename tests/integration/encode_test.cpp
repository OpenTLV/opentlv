#include "generator.hpp"
#include "structure_model.hpp"

#include <opentlv/document/document.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

// The implementation of docs/document-encode.md against the reference
// writer. Random documents are parsed and edited, then the whole document
// and every subtree is measured and encoded in each length field and byte
// order. Each result, size and byte must match the reference writer's
// encoding of the same events, which decodes nothing and computes every
// length itself.

namespace {

using bytes = std::vector<uint8_t>;
using integration_test::generator;

constexpr uint8_t filler = 0x5A;

// Tags 20 to 2F are constructed and every other tag is primitive.
opentlv_result_t shape(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    *kind = (tag->data[0] & 0xF0) == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

const opentlv_classifier_t classifier{shape, nullptr};

// Documents with one-, two- and three-byte tags, length fields of one, two
// and four bytes, and both byte orders.
const opentlv_fixed_format_t formats[] = {
    {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{2}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
    {{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{3}, {1, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
};

// Every length field width in both byte orders, with the document's tags.
std::vector<opentlv_fixed_format_t> destinations(const opentlv_fixed_format_t &format)
{
    std::vector<opentlv_fixed_format_t> out;
    for (const size_t width : {1, 2, 4, 8}) {
        for (const auto order : {OPENTLV_BYTE_ORDER_BIG_ENDIAN, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}) {
            out.push_back({format.identifier, {width, order}});
        }
    }
    return out;
}

// The document's depth-first events through the public reads, and for each
// node the half-open range of its own events. The walk does not recurse.
struct walked {
    std::vector<opentlv_event_t> events;
    std::vector<std::pair<const opentlv_document_node_t *, std::pair<size_t, size_t>>> nodes;
};

walked walk(const opentlv_document_t *document)
{
    walked out;
    std::vector<size_t> open; // Entries of out.nodes for the open constructed nodes.
    const opentlv_document_node_t *node = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, nullptr, &node));
    while (node) {
        opentlv_element_t element{};
        opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node, &element));
        EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, node, &kind));
        const bool begin = kind == OPENTLV_KIND_CONSTRUCTED;
        const size_t entry = out.nodes.size();
        out.nodes.push_back({node, {out.events.size(), 0}});
        out.events.push_back({begin ? OPENTLV_EVENT_KIND_BEGIN : OPENTLV_EVENT_KIND_ELEMENT,
                              open.size(), 0, element});
        const opentlv_document_node_t *following = nullptr;
        if (begin) {
            EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, node, &following));
            if (following) {
                open.push_back(entry);
                node = following;
                continue;
            }
            out.events.push_back({OPENTLV_EVENT_KIND_END, open.size(), 0, {}});
        }
        out.nodes[entry].second.second = out.events.size();
        EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &following));
        while (!following && !open.empty()) {
            EXPECT_EQ(OPENTLV_OK, opentlv_document_parent(document, node, &node));
            out.events.push_back({OPENTLV_EVENT_KIND_END, open.size() - 1, 0, {}});
            out.nodes[open.back()].second.second = out.events.size();
            open.pop_back();
            EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &following));
        }
        node = following;
    }
    return out;
}

// The frames a writer needs for events: the most constructed elements open at once.
size_t frames_for(const std::vector<opentlv_event_t> &events)
{
    size_t open = 0, most = 0;
    for (const auto &event : events) {
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            most = std::max(most, ++open);
        } else if (event.kind == OPENTLV_EVENT_KIND_END) {
            --open;
        }
    }
    return most;
}

// Measure and encode node, or the whole document when node is null, in
// format, and compare with the reference writer's encoding of events. A
// short buffer and one frame too few must fail without writing.
void compare(const opentlv_document_t *document, const opentlv_document_node_t *node,
             const std::vector<opentlv_event_t> &events, const opentlv_fixed_format_t &format,
             std::vector<opentlv_result_t> &seen)
{
    const auto expected = structure_model::write(events, format, classifier, SIZE_MAX);
    size_t size = 99;
    const auto measured = opentlv_document_measure(document, node, &format, &size);
    seen.push_back(measured);
    if (expected.result != OPENTLV_OK) {
        // Only a narrower length field can reject a document's events.
        EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, expected.result);
        EXPECT_EQ(expected.result, measured);
        EXPECT_EQ(99U, size);
        size_t written = 99;
        EXPECT_EQ(expected.result, opentlv_document_encode(document, node, &format, nullptr, 0,
                                                           nullptr, 0, &written));
        EXPECT_EQ(99U, written);
        return;
    }
    ASSERT_EQ(OPENTLV_OK, measured);
    ASSERT_EQ(expected.bytes.size(), size);
    const size_t frames = frames_for(events);
    std::vector<opentlv_frame_t> workspace(frames + 1);
    bytes output(size + 1, filler);
    size_t written = 99;
    if (size > 0) {
        EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT,
                  opentlv_document_encode(document, node, &format, output.data(), size - 1,
                                          workspace.data(), frames, &written));
        EXPECT_EQ(size, written);
        EXPECT_EQ(bytes(size + 1, filler), output);
    }
    if (frames > 0) {
        written = 99;
        EXPECT_EQ(OPENTLV_ERR_DEPTH,
                  opentlv_document_encode(document, node, &format, output.data(), size,
                                          workspace.data(), frames - 1, &written));
        EXPECT_EQ(99U, written);
        EXPECT_EQ(bytes(size + 1, filler), output);
    }
    EXPECT_EQ(OPENTLV_OK, opentlv_document_encode(document, node, &format, output.data(), size,
                                                  workspace.data(), frames, &written));
    EXPECT_EQ(size, written);
    EXPECT_EQ(filler, output[size]);
    output.pop_back();
    EXPECT_EQ(expected.bytes, output);
}

// Compare the whole document and each node's subtree in every destination.
void compare_all(const opentlv_document_t *document, const opentlv_fixed_format_t &format,
                 std::vector<opentlv_result_t> &seen)
{
    const auto tree = walk(document);
    for (const auto &destination : destinations(format)) {
        SCOPED_TRACE(testing::Message()
                     << "length field " << destination.length.size
                     << (destination.length.byte_order == OPENTLV_BYTE_ORDER_BIG_ENDIAN
                             ? " big-endian"
                             : " little-endian"));
        compare(document, nullptr, tree.events, destination, seen);
        for (const auto &[node, range] : tree.nodes) {
            const std::vector<opentlv_event_t> subtree(tree.events.begin() + range.first,
                                                       tree.events.begin() + range.second);
            compare(document, node, subtree, destination, seen);
        }
    }
}

// Random bytes for a tag that classifies as constructed or primitive.
const bytes &random_tag(generator &g, const opentlv_fixed_format_t &format, bool constructed,
                        std::deque<bytes> &kept)
{
    bytes &tag = kept.emplace_back(format.identifier.size, 0x00);
    for (auto &byte : tag) {
        byte = static_cast<uint8_t>(g.next());
    }
    tag[0] = static_cast<uint8_t>(constructed ? 0x20 | g.below(16) : 0x01 + g.below(15));
    return tag;
}

// A payload that is usually short and sometimes fills a one-byte length field.
const bytes &random_payload(generator &g, std::deque<bytes> &kept)
{
    const size_t size = g.chance(70) ? g.below(4) : g.chance(70) ? g.below(60) : 200 + g.below(80);
    bytes &payload = kept.emplace_back(size, 0x00);
    for (auto &byte : payload) {
        byte = static_cast<uint8_t>(g.next());
    }
    return payload;
}

// A random stream of roots up to four levels deep, written by the reference
// writer. A value too long for the length field ends the stream early.
bytes random_input(generator &g, const opentlv_fixed_format_t &format)
{
    std::deque<bytes> kept;
    std::vector<opentlv_event_t> events;
    size_t open = 0;
    for (size_t budget = g.below(12); budget > 0 || open > 0;) {
        if (open > 0 && (budget == 0 || g.chance(30))) {
            events.push_back({OPENTLV_EVENT_KIND_END, 0, 0, {}});
            --open;
            continue;
        }
        --budget;
        const bool begin = g.chance(35) && open < 4;
        const bytes &tag = random_tag(g, format, begin, kept);
        if (begin) {
            events.push_back(
                {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{tag.data(), tag.size()}, {nullptr, 0}}});
            ++open;
            continue;
        }
        const bytes &payload = random_payload(g, kept);
        events.push_back({OPENTLV_EVENT_KIND_ELEMENT,
                          0,
                          0,
                          {{tag.data(), tag.size()},
                           {payload.empty() ? nullptr : payload.data(), payload.size()}}});
    }
    const auto written = structure_model::write(events, format, classifier, SIZE_MAX);
    return written.result == OPENTLV_OK ? written.bytes : bytes{};
}

// Insert, erase or replace a random node. A rejected edit changes nothing.
void random_edit(generator &g, opentlv_document_t *document, const opentlv_fixed_format_t &format)
{
    const auto tree = walk(document);
    const auto pick = [&]() -> const opentlv_document_node_t * {
        return tree.nodes.empty() ? nullptr : tree.nodes[g.below(tree.nodes.size())].first;
    };
    std::deque<bytes> kept;
    const bool constructed = g.chance(30);
    const bytes &tag = random_tag(g, format, constructed, kept);
    opentlv_element_t element{{tag.data(), tag.size()}, {nullptr, 0}};
    if (!constructed) {
        const bytes &payload = random_payload(g, kept);
        element.value = {payload.empty() ? nullptr : payload.data(), payload.size()};
    }
    const size_t roll = g.below(100);
    const opentlv_document_node_t *target = pick();
    if (target && roll < 20) {
        EXPECT_EQ(OPENTLV_OK, opentlv_document_erase(document, target));
        return;
    }
    if (target && roll < 40) {
        const auto result = opentlv_document_replace(document, target, &element, nullptr);
        EXPECT_TRUE(result == OPENTLV_OK || result == OPENTLV_ERR_INVALID_LENGTH) << result;
        return;
    }
    // Insert into a constructed node, or among the roots, before one of its children.
    opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
    if (target) {
        EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, target, &kind));
    }
    const opentlv_document_node_t *parent =
        kind == OPENTLV_KIND_CONSTRUCTED && g.chance(80) ? target : nullptr;
    const opentlv_document_node_t *before = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, parent, &before));
    for (size_t skip = g.below(4); before && skip > 0; --skip) {
        EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, before, &before));
    }
    const auto result = opentlv_document_insert(document, parent, before, &element, nullptr);
    EXPECT_TRUE(result == OPENTLV_OK || result == OPENTLV_ERR_INVALID_LENGTH) << result;
}

TEST(DocumentEncodeModel, EncodesParsedAndEditedDocumentsLikeTheReferenceWriter)
{
    std::vector<opentlv_result_t> seen;
    for (const auto &format : formats) {
        for (uint64_t seed = 0; seed < 24; ++seed) {
            SCOPED_TRACE(testing::Message()
                         << "tag width " << format.identifier.size << ", length field "
                         << format.length.size << ", seed " << seed);
            generator g(seed * 4 + format.identifier.size);
            const bytes input = random_input(g, format);
            const opentlv_document_options_t options{format,   classifier, nullptr, SIZE_MAX,
                                                     SIZE_MAX, SIZE_MAX,   0};
            std::vector<opentlv_frame_t> frames(8);
            opentlv_document_t *document = nullptr;
            ASSERT_EQ(OPENTLV_OK, opentlv_document_parse(
                                      &options, input.empty() ? nullptr : input.data(),
                                      input.size(), frames.data(), frames.size(), &document));
            // A parsed document encodes back to its input in its own format.
            bytes output(input.size());
            size_t written = 0;
            EXPECT_EQ(OPENTLV_OK, opentlv_document_encode(document, nullptr, &format,
                                                          output.empty() ? nullptr : output.data(),
                                                          output.size(), frames.data(),
                                                          frames.size(), &written));
            EXPECT_EQ(input, output);
            compare_all(document, format, seen);
            for (size_t edit = 0; edit < 6 && !::testing::Test::HasFailure(); ++edit) {
                random_edit(g, document, format);
                compare_all(document, format, seen);
            }
            opentlv_document_destroy(document);
            if (::testing::Test::HasFailure()) {
                return;
            }
        }
    }
    // The vectors reach both outcomes of measuring.
    EXPECT_NE(0, std::count(seen.begin(), seen.end(), OPENTLV_OK));
    EXPECT_NE(0, std::count(seen.begin(), seen.end(), OPENTLV_ERR_INVALID_LENGTH));
}

} // namespace
