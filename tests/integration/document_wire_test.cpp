#include "../document/heap.hpp"
#include "generator.hpp"
#include "import_model.hpp"
#include "structure_model.hpp"

#include <opentlv/document/document.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>
#include <opentlv/io/reader/tree_reader.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// End-to-end checks of the Document wire functions together: parsing, the
// builder, wire-backed edits, source locations, measuring and encoding. The
// expected bytes come from literal vectors or from the reference writer's
// encoding of an independent tree model, never from OpenTLV itself. Every
// input is overwritten as soon as a call returns, so a document that kept a
// pointer into it fails. Every workspace ends with guard frames that no call
// may write.

namespace {

using bytes = std::vector<uint8_t>;
using document_test::heap;
using integration_test::generator;

constexpr size_t unlimited = SIZE_MAX;
constexpr uint8_t filler = 0x5A;
constexpr uint8_t wiped = 0xEE;

// Tags 20 to 2F are constructed and every other tag is primitive.
opentlv_result_t shape(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    *kind = (tag->data[0] & 0xF0) == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

const opentlv_classifier_t classifier{shape, nullptr};

const opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
const opentlv_fixed_format_t two_little{{1}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};
const opentlv_fixed_format_t four_big{{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};

// One-, two- and three-byte tags, length fields of one, two and four bytes,
// and both byte orders.
const opentlv_fixed_format_t formats[] = {
    {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{2}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
    {{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
    {{3}, {1, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}},
};

// Every length field width in both byte orders, with the tags of format.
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

const opentlv_document_node_t *unchanged_node()
{
    static int marker;
    return reinterpret_cast<const opentlv_document_node_t *>(&marker);
}

opentlv_document_t *unchanged_document()
{
    static int marker;
    return reinterpret_cast<opentlv_document_t *>(&marker);
}

using owner = std::unique_ptr<opentlv_document_t, decltype(&opentlv_document_destroy)>;

// A workspace of `capacity` frames followed by guard frames. Calls receive
// the whole array with `capacity`, so a write past it changes a guard.
class workspace {
public:
    explicit workspace(size_t capacity) : capacity_(capacity), frames_(capacity + guards)
    {
        for (auto &frame : frames_) {
            frame = {pattern, pattern};
        }
    }

    opentlv_frame_t *data() { return frames_.data(); }
    size_t capacity() const { return capacity_; }
    bool guarded() const
    {
        return std::all_of(frames_.begin() + static_cast<std::ptrdiff_t>(capacity_), frames_.end(),
                           [](const opentlv_frame_t &frame) {
                               return frame.start == pattern && frame.end == pattern;
                           });
    }

private:
    static constexpr size_t guards = 2;
    static constexpr size_t pattern = static_cast<size_t>(0xA5A5A5A5U);
    size_t capacity_;
    std::vector<opentlv_frame_t> frames_;
};

// A copy of input that the caller overwrites once the call under test has
// returned.
class scratch {
public:
    explicit scratch(const bytes &input) : bytes_(input) {}
    ~scratch() { wipe(); }
    scratch(const scratch &) = delete;
    scratch &operator=(const scratch &) = delete;

    const uint8_t *data() const { return bytes_.empty() ? nullptr : bytes_.data(); }
    size_t size() const { return bytes_.size(); }
    void wipe() { std::fill(bytes_.begin(), bytes_.end(), wiped); }

private:
    bytes bytes_;
};

// Measure and encode node, or the whole document when node is null. The
// encoding fills exactly the measured size, and the workspace guards survive.
bytes encoded(const opentlv_document_t *document, const opentlv_document_node_t *node,
              const opentlv_fixed_format_t &format)
{
    size_t size = 0;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_measure(document, node, &format, &size));
    bytes out(size + 1, filler);
    workspace frames(64);
    size_t written = 0;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_encode(document, node, &format, out.data(), size,
                                                  frames.data(), frames.capacity(), &written));
    EXPECT_EQ(size, written);
    EXPECT_EQ(filler, out[size]);
    EXPECT_TRUE(frames.guarded());
    out.pop_back();
    return out;
}

uint64_t revision_of(const opentlv_document_t *document)
{
    uint64_t revision = UINT64_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &revision));
    return revision;
}

// The n-th child of parent, or of the roots when parent is null.
const opentlv_document_node_t *child(const opentlv_document_t *document,
                                     const opentlv_document_node_t *parent, size_t n)
{
    const opentlv_document_node_t *node = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, parent, &node));
    for (; node && n > 0; --n) {
        EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &node));
    }
    EXPECT_NE(nullptr, node);
    return node;
}

// The node's recorded source location as offset+size.
std::string where(const opentlv_document_t *document, const opentlv_document_node_t *node)
{
    opentlv_document_source_location_t location{SIZE_MAX, SIZE_MAX};
    EXPECT_EQ(OPENTLV_OK, opentlv_document_source_location(document, node, &location));
    return std::to_string(location.offset) + '+' + std::to_string(location.size);
}

bytes concat(std::initializer_list<bytes> parts)
{
    bytes out;
    for (const auto &part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

// An independent model of a document's tree: each node's tag, kind and
// payload, the handle the document gave it, and the source location that the
// document must report for it.
struct item {
    bytes tag;
    bool constructed = false;
    bytes payload;
    std::vector<item> children;
    const opentlv_document_node_t *handle = nullptr;
    opentlv_document_source_location_t location{0, 0};
};

using forest = std::vector<item>;
using path = std::vector<size_t>; // Child indexes from the roots.

void append_events(const item &node, std::vector<opentlv_event_t> &out)
{
    opentlv_element_t element{{node.tag.data(), node.tag.size()}, {nullptr, 0}};
    if (!node.constructed) {
        element.value = {node.payload.empty() ? nullptr : node.payload.data(), node.payload.size()};
        out.push_back({OPENTLV_EVENT_KIND_ELEMENT, 0, 0, element});
        return;
    }
    out.push_back({OPENTLV_EVENT_KIND_BEGIN, 0, 0, element});
    for (const auto &next : node.children) {
        append_events(next, out);
    }
    out.push_back({OPENTLV_EVENT_KIND_END, 0, 0, {}});
}

// The reference writer's encoding of roots, which shares no code with the
// Tree Writer or the Document.
structure_model::encoding reference(const forest &roots, const opentlv_fixed_format_t &format)
{
    std::vector<opentlv_event_t> events;
    for (const auto &root : roots) {
        append_events(root, events);
    }
    return structure_model::write(events, format, classifier, SIZE_MAX);
}

// Constructed levels in node, counting node itself, which is the workspace a
// reader needs for it.
size_t nesting(const item &node)
{
    size_t most = 0;
    for (const auto &next : node.children) {
        most = std::max(most, nesting(next));
    }
    return node.constructed ? 1 + most : 0;
}

size_t nesting(const forest &roots)
{
    size_t most = 0;
    for (const auto &root : roots) {
        most = std::max(most, nesting(root));
    }
    return most;
}

// Record the extent of node and its descendants in an encoding where node
// starts at offset. Returns node's encoded size.
size_t locate(item &node, size_t offset, size_t header)
{
    size_t value = node.payload.size();
    if (node.constructed) {
        value = 0;
        for (auto &next : node.children) {
            value += locate(next, offset + header + value, header);
        }
    }
    node.location = {offset, header + value};
    return header + value;
}

void locate(forest &roots, size_t header)
{
    size_t offset = 0;
    for (auto &root : roots) {
        offset += locate(root, offset, header);
    }
}

// Clear the handles and locations of a copy that another document will hold.
void forget(item &node)
{
    node.handle = nullptr;
    node.location = {0, 0};
    for (auto &next : node.children) {
        forget(next);
    }
}

forest forgotten(forest roots)
{
    for (auto &root : roots) {
        forget(root);
    }
    return roots;
}

void collect(const forest &level, path &prefix, std::vector<path> &out)
{
    for (size_t i = 0; i < level.size(); ++i) {
        prefix.push_back(i);
        out.push_back(prefix);
        collect(level[i].children, prefix, out);
        prefix.pop_back();
    }
}

// Every node's path in document order.
std::vector<path> paths(const forest &roots)
{
    std::vector<path> out;
    path prefix;
    collect(roots, prefix, out);
    return out;
}

// The roots for an empty path, or the children of the node at p.
forest &children(forest &roots, const path &p)
{
    forest *level = &roots;
    for (const size_t index : p) {
        level = &(*level)[index].children;
    }
    return *level;
}

item &at(forest &roots, const path &p)
{
    return children(roots, path(p.begin(), p.end() - 1))[p.back()];
}

// Compare the document's nodes below parent with level. Every node must have
// the model's tag, kind, owned bytes, parent and source location, and a model
// node that already has a handle must keep it. A new node takes its handle.
void sync_level(const opentlv_document_t *document, const opentlv_document_node_t *parent,
                forest &level, bool located)
{
    const opentlv_document_node_t *node = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(document, parent, &node));
    for (auto &expected : level) {
        ASSERT_NE(nullptr, node) << "missing node";
        if (expected.handle) {
            EXPECT_EQ(expected.handle, node);
        }
        expected.handle = node;
        opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
        opentlv_element_t element{};
        const opentlv_document_node_t *up = unchanged_node();
        EXPECT_EQ(OPENTLV_OK, opentlv_document_kind(document, node, &kind));
        EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node, &element));
        EXPECT_EQ(OPENTLV_OK, opentlv_document_parent(document, node, &up));
        EXPECT_EQ(parent, up);
        EXPECT_EQ(expected.constructed ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE, kind);
        EXPECT_EQ(import_model::hex(expected.tag.data(), expected.tag.size()),
                  import_model::hex(element.tag.data, element.tag.size));
        EXPECT_EQ(import_model::hex(expected.payload.data(), expected.payload.size()),
                  import_model::hex(element.value.data, static_cast<size_t>(element.value.size)));
        const opentlv_document_source_location_t want =
            located ? expected.location : opentlv_document_source_location_t{};
        EXPECT_EQ(std::to_string(want.offset) + '+' + std::to_string(want.size),
                  where(document, node));
        if (expected.constructed) {
            sync_level(document, node, expected.children, located);
        }
        EXPECT_EQ(OPENTLV_OK, opentlv_document_next_sibling(document, node, &node));
    }
    EXPECT_EQ(nullptr, node) << "extra node";
}

void sync(const opentlv_document_t *document, forest &roots, bool located)
{
    sync_level(document, nullptr, roots, located);
}

bytes random_tag(generator &g, const opentlv_fixed_format_t &format, bool constructed)
{
    bytes tag(format.identifier.size);
    for (auto &byte : tag) {
        byte = static_cast<uint8_t>(g.next());
    }
    tag[0] = static_cast<uint8_t>(constructed ? 0x20 | g.below(16) : 0x01 + g.below(15));
    return tag;
}

// Usually short, sometimes long enough to fill or exceed a one-byte length.
bytes random_payload(generator &g)
{
    const size_t size = g.chance(70) ? g.below(4) : g.chance(75) ? g.below(40) : 200 + g.below(80);
    bytes payload(size);
    for (auto &byte : payload) {
        byte = static_cast<uint8_t>(g.next());
    }
    return payload;
}

item random_item(generator &g, const opentlv_fixed_format_t &format, size_t levels)
{
    item node;
    node.constructed = levels > 0 && g.chance(40);
    node.tag = random_tag(g, format, node.constructed);
    if (node.constructed) {
        for (size_t count = g.below(4); count > 0; --count) {
            node.children.push_back(random_item(g, format, levels - 1));
        }
    } else {
        node.payload = random_payload(g);
    }
    return node;
}

forest random_forest(generator &g, const opentlv_fixed_format_t &format, size_t levels,
                     size_t count)
{
    forest roots;
    for (; count > 0; --count) {
        roots.push_back(random_item(g, format, levels));
    }
    return roots;
}

// A random forest up to four levels deep whose encoding fits format, and that
// encoding.
forest random_document(generator &g, const opentlv_fixed_format_t &format, bytes &input)
{
    for (;;) {
        forest roots = random_forest(g, format, 4, g.below(5));
        auto encoding = reference(roots, format);
        if (encoding.result == OPENTLV_OK) {
            input = std::move(encoding.bytes);
            return roots;
        }
    }
}

// A random item whose own encoding fits format.
item random_fitting_item(generator &g, const opentlv_fixed_format_t &format, size_t levels)
{
    for (;;) {
        item node = random_item(g, format, levels);
        if (reference({node}, format).result == OPENTLV_OK) {
            return node;
        }
    }
}

// Parse input into a document with a workspace of exactly the input's
// nesting. A workspace one frame short fails first, publishing nothing.
opentlv_document_t *parse(const bytes &input, const opentlv_fixed_format_t &format, size_t frames,
                          const opentlv_allocator_t *allocator, uint32_t flags)
{
    const opentlv_document_options_t options{format,    classifier, allocator, unlimited,
                                             unlimited, unlimited,  flags};
    if (frames > 0) {
        workspace short_by_one(frames - 1);
        const scratch copy(input);
        opentlv_document_t *document = unchanged_document();
        EXPECT_EQ(OPENTLV_ERR_DEPTH,
                  opentlv_document_parse(&options, copy.data(), copy.size(), short_by_one.data(),
                                         frames - 1, &document));
        EXPECT_EQ(unchanged_document(), document);
        EXPECT_TRUE(short_by_one.guarded());
    }
    workspace exact(frames);
    scratch copy(input);
    opentlv_document_t *document = nullptr;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_parse(&options, copy.data(), copy.size(), exact.data(),
                                                 frames, &document));
    copy.wipe();
    EXPECT_TRUE(exact.guarded());
    return document;
}

TEST(DocumentWire, ReproducesLiteralVectorsAcrossParsingEditingAndEncoding)
{
    // Root 20 holds 01 = AA and 21, which holds 22, which holds 02 = BB.
    // Root 02 is empty.
    const bytes input{0x20, 0x0A, 0x01, 0x01, 0xAA, 0x21, 0x05,
                      0x22, 0x03, 0x02, 0x01, 0xBB, 0x02, 0x00};
    heap storage;
    const opentlv_allocator_t allocator = storage.allocator();
    const opentlv_document_options_t options{one_byte,
                                             classifier,
                                             &allocator,
                                             6,
                                             unlimited,
                                             unlimited,
                                             OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
    opentlv_document_t *parsed = unchanged_document();
    {
        // Three constructed levels need three frames.
        workspace frames(2);
        const scratch copy(input);
        EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_document_parse(&options, copy.data(), copy.size(),
                                                            frames.data(), 2, &parsed));
        EXPECT_EQ(unchanged_document(), parsed);
        EXPECT_TRUE(frames.guarded());
        EXPECT_TRUE(storage.live.empty());
    }
    {
        workspace frames(3);
        const scratch copy(input);
        ASSERT_EQ(OPENTLV_OK, opentlv_document_parse(&options, copy.data(), copy.size(),
                                                     frames.data(), 3, &parsed));
        EXPECT_TRUE(frames.guarded());
    }
    const owner document(parsed, opentlv_document_destroy);
    const opentlv_document_node_t *const n20 = child(parsed, nullptr, 0);
    const opentlv_document_node_t *const n01 = child(parsed, n20, 0);
    const opentlv_document_node_t *const n21 = child(parsed, n20, 1);
    const opentlv_document_node_t *const n22 = child(parsed, n21, 0);
    const opentlv_document_node_t *const bb = child(parsed, n22, 0);
    const opentlv_document_node_t *const n02 = child(parsed, nullptr, 1);
    EXPECT_EQ(input, encoded(parsed, nullptr, one_byte));
    EXPECT_EQ("0+12", where(parsed, n20));
    EXPECT_EQ("2+3", where(parsed, n01));
    EXPECT_EQ("5+7", where(parsed, n21));
    EXPECT_EQ("7+5", where(parsed, n22));
    EXPECT_EQ("9+3", where(parsed, bb));
    EXPECT_EQ("12+2", where(parsed, n02));
    EXPECT_EQ(0U, revision_of(parsed));
    opentlv_element_t aa{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_element(parsed, n01, &aa));

    // Insert 23, holding 03 = CC DD and an empty 24, as the first child of
    // 22. Every ancestor's length grows by the new element's eight bytes.
    const bytes value{0x03, 0x02, 0xCC, 0xDD, 0x24, 0x00};
    const opentlv_document_node_t *n23 = unchanged_node();
    {
        const bytes tag{0x23};
        const scratch copy(value);
        const opentlv_element_t element{{tag.data(), 1}, {copy.data(), copy.size()}};
        // The empty constructed child 24 needs a frame.
        workspace none(0);
        EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_document_insert_constructed(parsed, n22, bb, &element,
                                                                         none.data(), 0, &n23));
        EXPECT_EQ(unchanged_node(), n23);
        EXPECT_TRUE(none.guarded());
        EXPECT_EQ(input, encoded(parsed, nullptr, one_byte));
        EXPECT_EQ(0U, revision_of(parsed));
        workspace one(1);
        ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed(parsed, n22, bb, &element,
                                                                  one.data(), 1, &n23));
        EXPECT_TRUE(one.guarded());
    }
    const bytes inserted{0x20, 0x12, 0x01, 0x01, 0xAA, 0x21, 0x0D, 0x22, 0x0B, 0x23, 0x06,
                         0x03, 0x02, 0xCC, 0xDD, 0x24, 0x00, 0x02, 0x01, 0xBB, 0x02, 0x00};
    EXPECT_EQ(inserted, encoded(parsed, nullptr, one_byte));
    EXPECT_EQ(1U, revision_of(parsed));
    EXPECT_EQ(n23, child(parsed, n22, 0));
    const opentlv_document_node_t *const cc = child(parsed, n23, 0);
    EXPECT_EQ("0+8", where(parsed, n23));
    EXPECT_EQ("2+4", where(parsed, cc));
    EXPECT_EQ("6+2", where(parsed, child(parsed, n23, 1)));
    // Recorded locations describe the original input, whatever the edits.
    EXPECT_EQ("0+12", where(parsed, n20));
    EXPECT_EQ("7+5", where(parsed, n22));

    // Select root 26 from another buffer with the Tree Reader and insert its
    // exact span as the first child of 21.
    const bytes source{0x02, 0x01, 0xFF, 0x26, 0x04, 0x05, 0x02, 0xEE, 0xEF, 0x07, 0x00};
    const opentlv_document_node_t *n26 = unchanged_node();
    {
        scratch copy(source);
        workspace reading(1);
        opentlv_tree_reader_t reader{};
        opentlv_event_t event{};
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(&reader, copy.data(), copy.size(), &one_byte,
                                                       &classifier, reading.data(), 1));
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
        ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_next(&reader, &event));
        ASSERT_EQ(OPENTLV_EVENT_KIND_BEGIN, event.kind);
        const size_t span = 2 + static_cast<size_t>(event.element.value.size);
        EXPECT_EQ(6U, span);
        // A span with a trailing byte, or one byte short, is not one element.
        workspace frames(1);
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                  opentlv_document_insert_subtree(parsed, n21, n22, copy.data() + event.offset,
                                                  span + 1, frames.data(), 1, &n26));
        EXPECT_EQ(OPENTLV_ERR_TRUNCATED,
                  opentlv_document_insert_subtree(parsed, n21, n22, copy.data() + event.offset,
                                                  span - 1, frames.data(), 1, &n26));
        EXPECT_EQ(unchanged_node(), n26);
        EXPECT_EQ(1U, revision_of(parsed));
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_document_insert_subtree(parsed, n21, n22, copy.data() + event.offset,
                                                  span, frames.data(), 1, &n26));
        EXPECT_TRUE(frames.guarded());
        copy.wipe();
    }
    const bytes selected{0x20, 0x18, 0x01, 0x01, 0xAA, 0x21, 0x13, 0x26, 0x04, 0x05,
                         0x02, 0xEE, 0xEF, 0x22, 0x0B, 0x23, 0x06, 0x03, 0x02, 0xCC,
                         0xDD, 0x24, 0x00, 0x02, 0x01, 0xBB, 0x02, 0x00};
    EXPECT_EQ(selected, encoded(parsed, nullptr, one_byte));
    EXPECT_EQ(2U, revision_of(parsed));
    EXPECT_EQ(n26, child(parsed, n21, 0));
    EXPECT_EQ("0+6", where(parsed, n26));
    EXPECT_EQ("2+4", where(parsed, child(parsed, n26, 0)));
    EXPECT_EQ((bytes{0x26, 0x04, 0x05, 0x02, 0xEE, 0xEF}), encoded(parsed, n26, one_byte));

    // Replacing 23 with a value borrowed from its own child 03 = CC DD fails:
    // CC declares 221 value bytes that the value does not hold.
    {
        opentlv_element_t borrowed{};
        ASSERT_EQ(OPENTLV_OK, opentlv_document_element(parsed, cc, &borrowed));
        const bytes tag{0x23};
        const opentlv_element_t replacement{{tag.data(), 1}, borrowed.value};
        const opentlv_document_node_t *out = unchanged_node();
        workspace frames(1);
        EXPECT_EQ(OPENTLV_ERR_TRUNCATED, opentlv_document_replace_constructed(
                                             parsed, n23, &replacement, frames.data(), 1, &out));
        EXPECT_EQ(unchanged_node(), out);
        EXPECT_EQ(selected, encoded(parsed, nullptr, one_byte));
        EXPECT_EQ(2U, revision_of(parsed));
        EXPECT_EQ(n23, child(parsed, n22, 0));
    }

    // Replace 22 and its subtree with 22 holding an empty 08. The ancestors
    // shrink by nine bytes.
    const opentlv_document_node_t *replaced = unchanged_node();
    {
        const bytes tag{0x22};
        const scratch copy(bytes{0x08, 0x00});
        const opentlv_element_t element{{tag.data(), 1}, {copy.data(), copy.size()}};
        ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed(parsed, n22, &element, nullptr,
                                                                   0, &replaced));
    }
    const bytes shrunk{0x20, 0x0F, 0x01, 0x01, 0xAA, 0x21, 0x0A, 0x26, 0x04, 0x05,
                       0x02, 0xEE, 0xEF, 0x22, 0x02, 0x08, 0x00, 0x02, 0x00};
    EXPECT_EQ(shrunk, encoded(parsed, nullptr, one_byte));
    EXPECT_EQ(3U, revision_of(parsed));
    EXPECT_EQ(replaced, child(parsed, n21, 1));
    EXPECT_EQ("0+4", where(parsed, replaced));
    EXPECT_EQ("2+2", where(parsed, child(parsed, replaced, 0)));
    EXPECT_EQ("5+7", where(parsed, n21));

    // Erase 01 = AA. Its view was valid until now, across three edits.
    opentlv_element_t still{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_element(parsed, n01, &still));
    EXPECT_EQ(aa.value.data, still.value.data);
    EXPECT_EQ(0xAA, still.value.data[0]);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(parsed, n01));
    const bytes erased{0x20, 0x0C, 0x21, 0x0A, 0x26, 0x04, 0x05, 0x02,
                       0xEE, 0xEF, 0x22, 0x02, 0x08, 0x00, 0x02, 0x00};
    EXPECT_EQ(erased, encoded(parsed, nullptr, one_byte));
    EXPECT_EQ(4U, revision_of(parsed));

    // The same seven nodes with two-byte little-endian and four-byte
    // big-endian lengths, each header one or three bytes longer.
    const bytes wider{0x20, 0x11, 0x00, 0x21, 0x0E, 0x00, 0x26, 0x05, 0x00, 0x05, 0x02, 0x00,
                      0xEE, 0xEF, 0x22, 0x03, 0x00, 0x08, 0x00, 0x00, 0x02, 0x00, 0x00};
    const bytes widest{0x20, 0x00, 0x00, 0x00, 0x1B, 0x21, 0x00, 0x00, 0x00, 0x16, 0x26, 0x00, 0x00,
                       0x00, 0x07, 0x05, 0x00, 0x00, 0x00, 0x02, 0xEE, 0xEF, 0x22, 0x00, 0x00, 0x00,
                       0x05, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00};
    EXPECT_EQ(wider, encoded(parsed, nullptr, two_little));
    EXPECT_EQ(widest, encoded(parsed, nullptr, four_big));
    EXPECT_EQ((bytes{0x26, 0x05, 0x00, 0x05, 0x02, 0x00, 0xEE, 0xEF}),
              encoded(parsed, n26, two_little));
    // Both wider encodings parse in their own format and encode back.
    for (const auto &[format, encoding] :
         {std::make_pair(two_little, wider), std::make_pair(four_big, widest)}) {
        const owner copy(parse(encoding, format, 3, nullptr, 0), opentlv_document_destroy);
        ASSERT_NE(nullptr, copy.get());
        EXPECT_EQ(encoding, encoded(copy.get(), nullptr, format));
        EXPECT_EQ(erased, encoded(copy.get(), nullptr, one_byte));
        // A 256-byte payload, which only the wider field holds, cannot be
        // narrowed. Its length is 00 01 in two little-endian bytes and
        // 00 00 01 00 in four big-endian bytes.
        const bytes framed = format.length.byte_order == OPENTLV_BYTE_ORDER_LITTLE_ENDIAN
                                 ? concat({{0x03, 0x00, 0x01}, bytes(256, filler)})
                                 : concat({{0x03, 0x00, 0x00, 0x01, 0x00}, bytes(256, filler)});
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_document_insert_subtree(copy.get(), nullptr, nullptr, framed.data(),
                                                  framed.size(), nullptr, 0, nullptr));
        size_t size = 99;
        EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
                  opentlv_document_measure(copy.get(), nullptr, &one_byte, &size));
        EXPECT_EQ(99U, size);
        bytes output(64, filler);
        size_t written = 99;
        workspace frames(3);
        EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
                  opentlv_document_encode(copy.get(), nullptr, &one_byte, output.data(),
                                          output.size(), frames.data(), 3, &written));
        EXPECT_EQ(99U, written);
        EXPECT_EQ(bytes(64, filler), output);
    }

    // A primitive that makes the root's value 256 bytes does not fit the
    // one-byte field. With one payload byte fewer, the value is exactly 255.
    {
        const bytes too_long = concat({{0x09, 0xF2}, bytes(242, filler)});
        const opentlv_document_node_t *out = unchanged_node();
        EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
                  opentlv_document_insert_subtree(parsed, replaced, nullptr, too_long.data(),
                                                  too_long.size(), nullptr, 0, &out));
        EXPECT_EQ(unchanged_node(), out);
        EXPECT_EQ(erased, encoded(parsed, nullptr, one_byte));
        EXPECT_EQ(4U, revision_of(parsed));
        const bytes fits = concat({{0x09, 0xF1}, bytes(241, filler)});
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_document_insert_subtree(parsed, replaced, nullptr, fits.data(),
                                                  fits.size(), nullptr, 0, &out));
        EXPECT_EQ("0+243", where(parsed, out));
    }
    const bytes full = concat({{0x20, 0xFF, 0x21, 0xFD, 0x26, 0x04, 0x05, 0x02, 0xEE, 0xEF, 0x22,
                                0xF5, 0x08, 0x00, 0x09, 0xF1},
                               bytes(241, filler),
                               {0x02, 0x00}});
    EXPECT_EQ(full, encoded(parsed, nullptr, one_byte));
    EXPECT_EQ(5U, revision_of(parsed));
    // Every surviving handle still reads its own node.
    EXPECT_EQ(n20, child(parsed, nullptr, 0));
    EXPECT_EQ(n21, child(parsed, n20, 0));
    EXPECT_EQ(n26, child(parsed, n21, 0));
    EXPECT_EQ(n02, child(parsed, nullptr, 1));
}

// A document parsed from a random input and its model. Wire-backed edits are
// predicted with the model and the reference writer, tried with a workspace
// one frame short and with a refused allocation at every request, and then
// committed. After each edit the document must match the model node by node
// and encode, as a whole and node by node, as the reference writer does.
class session {
public:
    struct counts {
        std::map<std::string, size_t> edits;
        std::map<opentlv_result_t, size_t> results;
        size_t injected = 0;
    };

    session(generator &g, const opentlv_fixed_format_t &format, bool located, counts &seen)
        : g_(g), format_(format), header_(structure_model::header_size(format)), located_(located),
          seen_(seen), allocator_(storage_.allocator())
    {
        bytes input;
        roots_ = random_document(g_, format_, input);
        document_ = parse(input, format_, nesting(roots_), &allocator_,
                          located ? OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS : 0);
        locate(roots_, header_);
        check();
    }

    ~session()
    {
        opentlv_document_destroy(document_);
        EXPECT_TRUE(storage_.live.empty());
    }

    session(const session &) = delete;
    session &operator=(const session &) = delete;

    void random_edit()
    {
        const auto all = paths(roots_);
        const size_t roll = g_.below(100);
        if (!all.empty() && roll < 10) {
            erase(all[g_.below(all.size())]);
        } else if (!all.empty() && roll < 20) {
            replace_with_primitive(all[g_.below(all.size())]);
        } else if (roll < 45) {
            insert_constructed(all);
        } else if (!all.empty() && roll < 65) {
            replace_constructed(all[g_.below(all.size())]);
        } else {
            insert_subtree(all);
        }
    }

private:
    struct state {
        bytes encoding;
        uint64_t revision;
        size_t blocks;
    };

    state snapshot() const
    {
        return {encoded(document_, nullptr, format_), revision_of(document_), storage_.live.size()};
    }

    void expect_unchanged(const state &before)
    {
        const auto after = snapshot();
        EXPECT_EQ(before.encoding, after.encoding);
        EXPECT_EQ(before.revision, after.revision);
        EXPECT_EQ(before.blocks, after.blocks);
        sync(document_, roots_, located_);
    }

    // The document matches the model, and the whole document and every
    // subtree encode as the reference writer encodes the model. The whole
    // document is also measured and encoded with every length field, and
    // every subtree with an eight-byte one, which counts the nodes that each
    // edit linked.
    void check()
    {
        sync(document_, roots_, located_);
        const auto whole = reference(roots_, format_);
        ASSERT_EQ(OPENTLV_OK, whole.result);
        EXPECT_EQ(whole.bytes, encoded(document_, nullptr, format_));
        const opentlv_fixed_format_t widest{format_.identifier,
                                            {8, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};
        for (const auto &p : paths(roots_)) {
            const item &node = at(roots_, p);
            EXPECT_EQ(reference({node}, format_).bytes, encoded(document_, node.handle, format_));
            EXPECT_EQ(reference({node}, widest).bytes, encoded(document_, node.handle, widest));
        }
        for (const auto &destination : destinations(format_)) {
            const auto expected = reference(roots_, destination);
            if (expected.result == OPENTLV_OK) {
                EXPECT_EQ(expected.bytes, encoded(document_, nullptr, destination));
            } else {
                size_t size = 99;
                EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
                          opentlv_document_measure(document_, nullptr, &destination, &size));
                EXPECT_EQ(99U, size);
            }
        }
        EXPECT_EQ(revision_, revision_of(document_));
    }

    // The insertion point: the roots or a constructed node, and a position
    // among its children, where the size of the list appends.
    std::pair<path, size_t> random_position(const std::vector<path> &all)
    {
        std::vector<path> parents{path{}};
        for (const auto &p : all) {
            if (at(roots_, p).constructed) {
                parents.push_back(p);
            }
        }
        path parent = parents[g_.below(parents.size())];
        const size_t index = g_.below(children(roots_, parent).size() + 1);
        return {parent, index};
    }

    const opentlv_document_node_t *handle_at(const path &parent, size_t index)
    {
        forest &level = children(roots_, parent);
        return index < level.size() ? level[index].handle : nullptr;
    }

    const opentlv_document_node_t *parent_handle(const path &parent)
    {
        return parent.empty() ? nullptr : at(roots_, parent).handle;
    }

    // A constructed item whose children encode to value, which may be too
    // long for the length field of the item itself.
    item random_container(bytes &value)
    {
        for (;;) {
            item node;
            node.constructed = true;
            node.tag = random_tag(g_, format_, true);
            node.children = random_forest(g_, format_, 3, g_.below(4));
            auto encoding = reference(node.children, format_);
            if (encoding.result == OPENTLV_OK) {
                value = std::move(encoding.bytes);
                return node;
            }
        }
    }

    // Try a wire-backed edit whose new subtree is fresh and whose call needs
    // `frames` frames. The model predicts the result: the edit succeeds unless
    // a length no longer fits, in which case nothing changes.
    template<class Call>
    void commit(const std::string &name, forest candidate, const path &created, size_t frames,
                const bytes &input, Call call)
    {
        ++seen_.edits[name];
        const opentlv_result_t expected = reference(candidate, format_).result == OPENTLV_OK
                                              ? OPENTLV_OK
                                              : OPENTLV_ERR_INVALID_LENGTH;
        const auto before = snapshot();
        const auto attempt = [&](size_t capacity, const opentlv_document_node_t **out) {
            workspace scratch_frames(capacity);
            scratch copy(input);
            const auto result = call(copy, scratch_frames.data(), capacity, out);
            copy.wipe();
            EXPECT_TRUE(scratch_frames.guarded());
            ++seen_.results[result];
            return result;
        };
        const opentlv_document_node_t *out = unchanged_node();
        if (expected != OPENTLV_OK) {
            EXPECT_EQ(expected, attempt(frames, &out));
            EXPECT_EQ(unchanged_node(), out);
            expect_unchanged(before);
            return;
        }
        if (frames > 0) {
            EXPECT_EQ(OPENTLV_ERR_DEPTH, attempt(frames - 1, &out));
            EXPECT_EQ(unchanged_node(), out);
            expect_unchanged(before);
        }
        // Refuse request k of the edit for k = 0, 1, ... until it needs no more.
        opentlv_result_t result = OPENTLV_ERR_ALLOCATION;
        for (size_t k = 0; result == OPENTLV_ERR_ALLOCATION && !::testing::Test::HasFailure();
             ++k) {
            storage_.fail_at = storage_.requests + k;
            storage_.failures = 0;
            result = attempt(frames, &out);
            storage_.fail_at = SIZE_MAX;
            if (result == OPENTLV_ERR_ALLOCATION) {
                EXPECT_EQ(1U, storage_.failures);
                EXPECT_EQ(unchanged_node(), out);
                expect_unchanged(before);
                ++seen_.injected;
            }
        }
        ASSERT_EQ(OPENTLV_OK, result);
        roots_ = std::move(candidate);
        ++revision_;
        sync(document_, roots_, located_);
        EXPECT_EQ(at(roots_, created).handle, out);
        check();
    }

    void insert_constructed(const std::vector<path> &all)
    {
        const auto [parent, index] = random_position(all);
        bytes value;
        item node = random_container(value);
        locate(node, 0, header_);
        const size_t frames = nesting(node.children);
        const bytes tag = node.tag;
        forest candidate = roots_;
        children(candidate, parent)
            .insert(children(candidate, parent).begin() + static_cast<std::ptrdiff_t>(index), node);
        path created = parent;
        created.push_back(index);
        const opentlv_document_node_t *destination = parent_handle(parent);
        const opentlv_document_node_t *before = handle_at(parent, index);
        commit("insert_constructed", std::move(candidate), created, frames, value,
               [&](const scratch &copy, opentlv_frame_t *workspace_frames, size_t capacity,
                   const opentlv_document_node_t **out) {
                   const opentlv_element_t element{{tag.data(), tag.size()},
                                                   {copy.data(), copy.size()}};
                   return opentlv_document_insert_constructed(
                       document_, destination, before, &element, workspace_frames, capacity, out);
               });
    }

    void replace_constructed(const path &target)
    {
        bytes value;
        item node = random_container(value);
        locate(node, 0, header_);
        const size_t frames = nesting(node.children);
        const bytes tag = node.tag;
        forest candidate = roots_;
        at(candidate, target) = node;
        const opentlv_document_node_t *old = at(roots_, target).handle;
        commit("replace_constructed", std::move(candidate), target, frames, value,
               [&](const scratch &copy, opentlv_frame_t *workspace_frames, size_t capacity,
                   const opentlv_document_node_t **out) {
                   const opentlv_element_t element{{tag.data(), tag.size()},
                                                   {copy.data(), copy.size()}};
                   return opentlv_document_replace_constructed(document_, old, &element,
                                                               workspace_frames, capacity, out);
               });
    }

    // Insert the span of a random element, or of an element selected from
    // the document's own encoding with the reference reader.
    void insert_subtree(const std::vector<path> &all)
    {
        const auto [parent, index] = random_position(all);
        item node;
        bytes span;
        if (!all.empty() && g_.chance(50)) {
            const bytes whole = encoded(document_, nullptr, format_);
            const auto trace = structure_model::read(whole, format_, classifier, 64);
            EXPECT_EQ(OPENTLV_END, trace.result);
            std::vector<const opentlv_event_t *> starts;
            for (const auto &event : trace.events) {
                if (event.kind != OPENTLV_EVENT_KIND_END) {
                    starts.push_back(&event);
                }
            }
            EXPECT_EQ(all.size(), starts.size());
            const size_t pick = g_.below(std::min(all.size(), starts.size()));
            const opentlv_event_t &event = *starts[pick];
            const auto first = whole.begin() + static_cast<std::ptrdiff_t>(event.offset);
            span.assign(first,
                        first + static_cast<std::ptrdiff_t>(
                                    header_ + static_cast<size_t>(event.element.value.size)));
            node = at(roots_, all[pick]);
            forget(node);
            ++seen_.edits["insert_subtree selected"];
        } else {
            node = random_fitting_item(g_, format_, 3);
            span = reference({node}, format_).bytes;
        }
        locate(node, 0, header_);
        const size_t frames = nesting(node);
        forest candidate = roots_;
        children(candidate, parent)
            .insert(children(candidate, parent).begin() + static_cast<std::ptrdiff_t>(index), node);
        path created = parent;
        created.push_back(index);
        const opentlv_document_node_t *destination = parent_handle(parent);
        const opentlv_document_node_t *before = handle_at(parent, index);
        commit("insert_subtree", std::move(candidate), created, frames, span,
               [&](const scratch &copy, opentlv_frame_t *workspace_frames, size_t capacity,
                   const opentlv_document_node_t **out) {
                   return opentlv_document_insert_subtree(document_, destination, before,
                                                          copy.data(), copy.size(),
                                                          workspace_frames, capacity, out);
               });
    }

    void erase(const path &target)
    {
        ++seen_.edits["erase"];
        ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(document_, at(roots_, target).handle));
        forest &level = children(roots_, path(target.begin(), target.end() - 1));
        level.erase(level.begin() + static_cast<std::ptrdiff_t>(target.back()));
        ++revision_;
        check();
    }

    // A primitive copied from an element has no source location.
    void replace_with_primitive(const path &target)
    {
        ++seen_.edits["replace"];
        item node;
        node.tag = random_tag(g_, format_, false);
        node.payload = random_payload(g_);
        forest candidate = roots_;
        at(candidate, target) = node;
        const opentlv_result_t expected = reference(candidate, format_).result == OPENTLV_OK
                                              ? OPENTLV_OK
                                              : OPENTLV_ERR_INVALID_LENGTH;
        const opentlv_element_t element{
            {node.tag.data(), node.tag.size()},
            {node.payload.empty() ? nullptr : node.payload.data(), node.payload.size()}};
        const auto before = snapshot();
        const opentlv_document_node_t *out = unchanged_node();
        const auto result =
            opentlv_document_replace(document_, at(roots_, target).handle, &element, &out);
        ++seen_.results[result];
        ASSERT_EQ(expected, result);
        if (result != OPENTLV_OK) {
            expect_unchanged(before);
            return;
        }
        roots_ = std::move(candidate);
        ++revision_;
        sync(document_, roots_, located_);
        EXPECT_EQ(at(roots_, target).handle, out);
        check();
    }

    generator &g_;
    opentlv_fixed_format_t format_;
    size_t header_;
    bool located_;
    counts &seen_;
    heap storage_;
    opentlv_allocator_t allocator_;
    opentlv_document_t *document_ = nullptr;
    forest roots_;
    uint64_t revision_ = 0;
};

TEST(DocumentWire, EditsFromWireLikeTheReferenceWriter)
{
    session::counts seen;
    for (size_t f = 0; f < 4; ++f) {
        for (uint64_t seed = 0; seed < 40 && !HasFailure(); ++seed) {
            generator g(seed * 4 + f);
            const bool located = g.chance(50);
            SCOPED_TRACE(testing::Message()
                         << "format " << f << ", seed " << seed << ", locations " << located);
            session run(g, formats[f], located, seen);
            for (size_t step = 0; step < 8 && !HasFailure(); ++step) {
                SCOPED_TRACE(testing::Message() << "edit " << step);
                run.random_edit();
            }
        }
    }
    // Every kind of edit ran, including selections from the document's own
    // encoding, and the edits reached each outcome.
    for (const auto *name : {"insert_constructed", "replace_constructed", "insert_subtree",
                             "insert_subtree selected", "erase", "replace"}) {
        EXPECT_LT(100U, seen.edits[name]) << name;
    }
    for (const auto result :
         {OPENTLV_OK, OPENTLV_ERR_INVALID_LENGTH, OPENTLV_ERR_DEPTH, OPENTLV_ERR_ALLOCATION}) {
        EXPECT_NE(0U, seen.results[result]) << opentlv_result_string(result);
    }
    EXPECT_LT(2000U, seen.injected);
}

TEST(DocumentWire, TranscodesThroughEveryLengthFieldAndBack)
{
    size_t transcoded = 0, narrowed = 0;
    for (size_t f = 0; f < 4; ++f) {
        const auto &format = formats[f];
        for (uint64_t seed = 0; seed < 30 && !HasFailure(); ++seed) {
            SCOPED_TRACE(testing::Message() << "format " << f << ", seed " << seed);
            generator g(1000 + seed * 4 + f);
            bytes input;
            forest roots = random_document(g, format, input);
            const owner document(parse(input, format, nesting(roots), nullptr, 0),
                                 opentlv_document_destroy);
            ASSERT_NE(nullptr, document.get());
            sync(document.get(), roots, false);
            for (const auto &destination : destinations(format)) {
                SCOPED_TRACE(testing::Message() << "length field " << destination.length.size
                                                << ", order " << destination.length.byte_order);
                const auto expected = reference(roots, destination);
                if (expected.result != OPENTLV_OK) {
                    // Only a narrower field can reject the tree.
                    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, expected.result);
                    EXPECT_LT(destination.length.size, format.length.size);
                    size_t size = 99;
                    EXPECT_EQ(
                        OPENTLV_ERR_INVALID_LENGTH,
                        opentlv_document_measure(document.get(), nullptr, &destination, &size));
                    EXPECT_EQ(99U, size);
                    ++narrowed;
                    continue;
                }
                const bytes output = encoded(document.get(), nullptr, destination);
                EXPECT_EQ(expected.bytes, output);
                // The output is a document in the destination format, with the
                // same nodes, and encodes back to the input.
                forest copy = forgotten(roots);
                const owner reparsed(parse(output, destination, nesting(roots), nullptr,
                                           OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS),
                                     opentlv_document_destroy);
                ASSERT_NE(nullptr, reparsed.get());
                locate(copy, structure_model::header_size(destination));
                sync(reparsed.get(), copy, true);
                EXPECT_EQ(input, encoded(reparsed.get(), nullptr, format));
                ++transcoded;
            }
        }
    }
    EXPECT_LT(500U, transcoded);
    EXPECT_LT(10U, narrowed);
}

TEST(DocumentWire, ReimportsEverySelectedElementAsItsOwnDocument)
{
    size_t selected = 0;
    for (size_t f = 0; f < 4; ++f) {
        const auto &format = formats[f];
        const size_t header = structure_model::header_size(format);
        for (uint64_t seed = 0; seed < 30 && !HasFailure(); ++seed) {
            SCOPED_TRACE(testing::Message() << "format " << f << ", seed " << seed);
            generator g(2000 + seed * 4 + f);
            bytes input;
            forest roots = random_document(g, format, input);
            const size_t depth = nesting(roots);
            const owner document(
                parse(input, format, depth, nullptr, OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS),
                opentlv_document_destroy);
            ASSERT_NE(nullptr, document.get());
            locate(roots, header);
            sync(document.get(), roots, true);
            // Each BEGIN or ELEMENT of the Tree Reader selects one node, in
            // document order. Its span is the node's encoding and location.
            const auto all = paths(roots);
            workspace frames(depth);
            opentlv_tree_reader_t reader{};
            ASSERT_EQ(OPENTLV_OK, opentlv_tree_reader_init(
                                      &reader, input.empty() ? nullptr : input.data(), input.size(),
                                      &format, &classifier, frames.data(), depth));
            opentlv_event_t event{};
            size_t index = 0;
            opentlv_result_t result;
            while ((result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK) {
                if (event.kind == OPENTLV_EVENT_KIND_END) {
                    continue;
                }
                ASSERT_LT(index, all.size());
                const item &node = at(roots, all[index++]);
                const auto first = input.begin() + static_cast<std::ptrdiff_t>(event.offset);
                const bytes span(
                    first, first + static_cast<std::ptrdiff_t>(
                                       header + static_cast<size_t>(event.element.value.size)));
                EXPECT_EQ(span, encoded(document.get(), node.handle, format));
                EXPECT_EQ(std::to_string(event.offset) + '+' + std::to_string(span.size()),
                          where(document.get(), node.handle));

                // Materialize the span in an empty document.
                heap storage;
                const opentlv_allocator_t allocator = storage.allocator();
                const opentlv_document_options_t options{format,
                                                         classifier,
                                                         &allocator,
                                                         unlimited,
                                                         unlimited,
                                                         unlimited,
                                                         OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
                opentlv_document_t *created = nullptr;
                ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &created));
                const owner single(created, opentlv_document_destroy);
                {
                    workspace own(nesting(node));
                    scratch copy(span);
                    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_subtree(
                                              created, nullptr, nullptr, copy.data(), copy.size(),
                                              own.data(), own.capacity(), nullptr));
                    copy.wipe();
                    EXPECT_TRUE(own.guarded());
                }
                forest alone{node};
                alone = forgotten(alone);
                locate(alone, header);
                sync(created, alone, true);
                EXPECT_EQ(span, encoded(created, nullptr, format));
                EXPECT_EQ(1U, revision_of(created));
                ++selected;
            }
            EXPECT_EQ(OPENTLV_END, result);
            EXPECT_EQ(all.size(), index);
            EXPECT_TRUE(frames.guarded());
        }
    }
    EXPECT_LT(400U, selected);
}

// The document's depth-first events, with views of its owned bytes. Each
// BEGIN or ELEMENT carries its model location as the offset, and a BEGIN
// declares its value size, so a builder records the parsed locations.
void events_of(const opentlv_document_t *document, const forest &level, size_t header,
               std::vector<opentlv_event_t> &out)
{
    for (const auto &node : level) {
        opentlv_element_t element{};
        EXPECT_EQ(OPENTLV_OK, opentlv_document_element(document, node.handle, &element));
        if (!node.constructed) {
            out.push_back({OPENTLV_EVENT_KIND_ELEMENT, 0, node.location.offset, element});
            continue;
        }
        element.value = {nullptr, node.location.size - header};
        out.push_back({OPENTLV_EVENT_KIND_BEGIN, 0, node.location.offset, element});
        events_of(document, node.children, header, out);
        out.push_back({OPENTLV_EVENT_KIND_END, 0, 0, {}});
    }
}

TEST(DocumentWire, RebuildsParsedDocumentsThroughTheBuilderLifecycle)
{
    size_t refused = 0, cancelled = 0;
    for (size_t f = 0; f < 4; ++f) {
        const auto &format = formats[f];
        const size_t header = structure_model::header_size(format);
        for (uint64_t seed = 0; seed < 16 && !HasFailure(); ++seed) {
            SCOPED_TRACE(testing::Message() << "format " << f << ", seed " << seed);
            generator g(3000 + seed * 4 + f);
            bytes input;
            forest roots = random_document(g, format, input);
            opentlv_document_t *source = parse(input, format, nesting(roots), nullptr, 0);
            ASSERT_NE(nullptr, source);
            sync(source, roots, false);
            locate(roots, header);
            std::vector<opentlv_event_t> events;
            events_of(source, roots, header, events);

            heap storage;
            const opentlv_allocator_t allocator = storage.allocator();
            const opentlv_document_options_t options{format,
                                                     classifier,
                                                     &allocator,
                                                     unlimited,
                                                     unlimited,
                                                     unlimited,
                                                     OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
            // Cancelling after any number of events releases every block.
            for (size_t cut = 0; cut <= events.size(); ++cut) {
                opentlv_document_builder_t *builder = nullptr;
                ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
                for (size_t i = 0; i < cut; ++i) {
                    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &events[i]));
                }
                opentlv_document_builder_destroy(builder);
                EXPECT_TRUE(storage.live.empty());
                ++cancelled;
            }

            // Each BEGIN and ELEMENT is first refused its allocation, which
            // changes nothing, and then added. An END never allocates.
            // Finishing fails while a node is open.
            opentlv_document_builder_t *builder = nullptr;
            ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create(&options, &builder));
            size_t open = 0;
            for (size_t i = 0; i < events.size(); ++i) {
                if (open > 0) {
                    opentlv_document_t *early = unchanged_document();
                    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                              opentlv_document_builder_finish(builder, &early));
                    EXPECT_EQ(unchanged_document(), early);
                }
                const size_t blocks = storage.live.size();
                storage.fail_at = storage.requests;
                storage.failures = 0;
                if (events[i].kind != OPENTLV_EVENT_KIND_END) {
                    EXPECT_EQ(OPENTLV_ERR_ALLOCATION,
                              opentlv_document_builder_add(builder, &events[i]));
                    EXPECT_EQ(1U, storage.failures);
                    EXPECT_EQ(blocks, storage.live.size());
                    storage.fail_at = SIZE_MAX;
                    ++refused;
                }
                EXPECT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &events[i]));
                EXPECT_EQ(events[i].kind == OPENTLV_EVENT_KIND_END ? 0U : 1U, storage.failures);
                storage.fail_at = SIZE_MAX;
                open += events[i].kind == OPENTLV_EVENT_KIND_BEGIN ? 1 : 0;
                open -= events[i].kind == OPENTLV_EVENT_KIND_END ? 1 : 0;
            }
            opentlv_document_t *built = nullptr;
            ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &built));
            // A finished builder accepts nothing more, and its document and
            // its source are independent of it.
            opentlv_document_t *again = unchanged_document();
            EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(builder, &again));
            EXPECT_EQ(unchanged_document(), again);
            if (!events.empty()) {
                EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
                          opentlv_document_builder_add(builder, &events[0]));
            }
            if (seed % 2 == 0) {
                opentlv_document_builder_destroy(builder);
                opentlv_document_destroy(source);
            } else {
                opentlv_document_destroy(source);
                opentlv_document_builder_destroy(builder);
            }
            forest copy = forgotten(roots);
            locate(copy, header);
            sync(built, copy, true);
            EXPECT_EQ(input, encoded(built, nullptr, format));
            EXPECT_EQ(0U, revision_of(built));
            opentlv_document_destroy(built);
            EXPECT_TRUE(storage.live.empty());
        }
    }
    EXPECT_LT(200U, refused);
    EXPECT_LT(400U, cancelled);
}

// The result of a span edit with malformed wire input, read from the
// reference reader: an empty span or one with trailing bytes is invalid, an
// incomplete root is truncated, and a child beyond its parent is a nesting
// error. OPENTLV_OK means that the change happens to be valid.
opentlv_result_t span_result(const bytes &span, const opentlv_fixed_format_t &format)
{
    if (span.empty()) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const auto trace = structure_model::read(span, format, classifier, span.size());
    if (trace.events.empty()) {
        return trace.result;
    }
    const size_t extent = structure_model::header_size(format) +
                          static_cast<size_t>(trace.events.front().element.value.size);
    if (extent < span.size()) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return trace.result == OPENTLV_END ? OPENTLV_OK : trace.result;
}

// The result of a constructed-value edit: an incomplete direct child is
// truncated and an incomplete child further down is a nesting error.
opentlv_result_t value_result(const bytes &value, const opentlv_fixed_format_t &format)
{
    const auto result = structure_model::read(value, format, classifier, value.size()).result;
    return result == OPENTLV_END ? OPENTLV_OK : result;
}

// Every prefix of input, input with a trailing byte, and input with each
// element's length one more and one less.
std::vector<bytes> damaged(const bytes &input, const opentlv_fixed_format_t &format)
{
    std::vector<bytes> out;
    for (size_t size = 0; size < input.size(); ++size) {
        out.emplace_back(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(size));
    }
    out.push_back(input);
    out.back().push_back(0x00);
    const auto trace = structure_model::read(input, format, classifier, input.size());
    for (const auto &event : trace.events) {
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            continue;
        }
        const size_t field = event.offset + format.identifier.size;
        const uint64_t length = structure_model::decode_length(input.data() + field, format.length);
        for (const int delta : {-1, 1}) {
            if ((delta < 0 && length == 0) ||
                (delta > 0 && length == structure_model::length_limit(format.length))) {
                continue;
            }
            bytes changed = input;
            structure_model::encode_length(delta < 0 ? length - 1 : length + 1, format.length,
                                           changed.data() + field);
            out.push_back(std::move(changed));
        }
    }
    return out;
}

TEST(DocumentWire, RejectsDamagedWireInputWithoutChangingTheDocument)
{
    std::map<opentlv_result_t, size_t> seen;
    for (size_t f = 0; f < 4; ++f) {
        const auto &format = formats[f];
        for (uint64_t seed = 0; seed < 16 && !HasFailure(); ++seed) {
            SCOPED_TRACE(testing::Message() << "format " << f << ", seed " << seed);
            generator g(4000 + seed * 4 + f);
            bytes input;
            forest roots = random_document(g, format, input);
            heap storage;
            const opentlv_allocator_t allocator = storage.allocator();
            const owner document(parse(input, format, nesting(roots), &allocator,
                                       OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS),
                                 opentlv_document_destroy);
            ASSERT_NE(nullptr, document.get());
            locate(roots, structure_model::header_size(format));
            sync(document.get(), roots, true);
            const bytes expected = encoded(document.get(), nullptr, format);
            const size_t blocks = storage.live.size();
            const auto all = paths(roots);
            const auto unchanged = [&]() {
                EXPECT_EQ(expected, encoded(document.get(), nullptr, format));
                EXPECT_EQ(0U, revision_of(document.get()));
                EXPECT_EQ(blocks, storage.live.size());
                sync(document.get(), roots, true);
            };

            // A damaged span of one random element, inserted among the roots.
            const item node = random_fitting_item(g, format, 3);
            for (const auto &span : damaged(reference({node}, format).bytes, format)) {
                const auto result = span_result(span, format);
                if (result == OPENTLV_OK) {
                    continue;
                }
                workspace frames(span.size());
                scratch copy(span);
                const opentlv_document_node_t *out = unchanged_node();
                EXPECT_EQ(result, opentlv_document_insert_subtree(
                                      document.get(), nullptr, nullptr, copy.data(), copy.size(),
                                      frames.data(), frames.capacity(), &out))
                    << import_model::hex(span.data(), span.size());
                copy.wipe();
                EXPECT_EQ(unchanged_node(), out);
                EXPECT_TRUE(frames.guarded());
                unchanged();
                ++seen[result];
            }

            // A damaged constructed value, inserted as a root or replacing a node.
            const forest nested = random_forest(g, format, 3, 1 + g.below(3));
            const auto encoding = reference(nested, format);
            if (encoding.result != OPENTLV_OK) {
                continue;
            }
            const bytes tag = random_tag(g, format, true);
            for (const auto &value : damaged(encoding.bytes, format)) {
                // The element's own length and its ancestors' lengths are
                // checked before any child is framed. A primitive with as many
                // payload bytes stands in for the element to predict them.
                const bool replace = !all.empty() && g.chance(50);
                const path target = replace ? all[g.below(all.size())] : path{};
                item stand_in;
                stand_in.tag = tag;
                stand_in.tag[0] = 0x01; // The reference writer checks the kind.
                stand_in.payload.assign(value.size(), 0x00);
                forest candidate = roots;
                if (replace) {
                    at(candidate, target) = stand_in;
                } else {
                    candidate.push_back(stand_in);
                }
                const auto result = reference(candidate, format).result != OPENTLV_OK
                                        ? OPENTLV_ERR_INVALID_LENGTH
                                        : value_result(value, format);
                if (result == OPENTLV_OK) {
                    continue;
                }
                workspace frames(value.size());
                scratch copy(value);
                const opentlv_element_t element{{tag.data(), tag.size()},
                                                {copy.data(), copy.size()}};
                const opentlv_document_node_t *out = unchanged_node();
                const auto actual = replace ? opentlv_document_replace_constructed(
                                                  document.get(), at(roots, target).handle,
                                                  &element, frames.data(), frames.capacity(), &out)
                                            : opentlv_document_insert_constructed(
                                                  document.get(), nullptr, nullptr, &element,
                                                  frames.data(), frames.capacity(), &out);
                EXPECT_EQ(result, actual) << import_model::hex(value.data(), value.size());
                copy.wipe();
                EXPECT_EQ(unchanged_node(), out);
                EXPECT_TRUE(frames.guarded());
                unchanged();
                ++seen[result];
            }
        }
    }
    for (const auto result : {OPENTLV_ERR_INVALID_ARG, OPENTLV_ERR_TRUNCATED, OPENTLV_ERR_NESTING,
                              OPENTLV_ERR_INVALID_LENGTH}) {
        EXPECT_LT(5U, seen[result]) << opentlv_result_string(result);
    }
}

} // namespace
