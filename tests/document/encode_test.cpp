#include "accounting.hpp"
#include "fixture.h"
#include "heap.hpp"

#include <opentlv/document/document.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

// Measuring and encoding in docs/document-encode.md: exact sizes and bytes
// in the document's format and in other length fields, the checks in their
// documented order, and calls that leave the document, its storage and
// every output byte of a failure unchanged.

namespace {

using bytes = std::vector<uint8_t>;
using document_test::expect_accounting;
using document_test::heap;

constexpr uint8_t filler = 0x5A; // Output bytes that a call must not write.

// Tags 20 to 2F are constructed and every other tag is primitive, unless
// drift is set: the policy then calls every tag primitive, as a classifier
// that changed its mind after the document was built.
struct policy {
    size_t calls = 0;
    bool drift = false;
};

opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    auto &self = *static_cast<policy *>(context);
    ++self.calls;
    const bool constructed = (tag->data[0] & 0xF0) == 0x20 && !self.drift;
    *kind = constructed ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

constexpr opentlv_fixed_format_t one_byte = document_test::one_byte;
constexpr opentlv_fixed_format_t two_byte{{1}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
constexpr opentlv_fixed_format_t two_little{{1}, {2, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};
constexpr opentlv_fixed_format_t four_byte{{1}, {4, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
constexpr opentlv_fixed_format_t eight_little{{1}, {8, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}};

// Root 20 holds 01 = AA and an empty 21, and root 02 is empty.
const bytes documented{0x20, 0x05, 0x01, 0x01, 0xAA, 0x21, 0x00, 0x02, 0x00};

// A document parsed from input through a caller's allocator. When the test
// ends, every block must have been released exactly once.
struct doc {
    explicit doc(const bytes &input, const opentlv_fixed_format_t &format = one_byte,
                 size_t max_depth = SIZE_MAX)
    {
        const opentlv_document_options_t options{
            format, {classify, &classes}, &allocator, max_depth, SIZE_MAX, SIZE_MAX, 0};
        std::vector<opentlv_frame_t> frames(64);
        EXPECT_EQ(OPENTLV_OK,
                  opentlv_document_parse(&options, input.empty() ? nullptr : input.data(),
                                         input.size(), frames.data(), frames.size(), &document));
    }

    ~doc()
    {
        opentlv_document_destroy(document);
        EXPECT_TRUE(storage.live.empty());
    }

    doc(const doc &) = delete;
    doc &operator=(const doc &) = delete;

    heap storage;
    opentlv_allocator_t allocator = storage.allocator();
    policy classes;
    opentlv_document_t *document = nullptr;
};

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

size_t measured(const opentlv_document_t *document, const opentlv_document_node_t *node,
                const opentlv_fixed_format_t &format)
{
    size_t size = SIZE_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_measure(document, node, &format, &size));
    return size;
}

// Encode into a buffer of capacity filler bytes with frames frames and
// return the bytes written. Bytes past the encoding must stay unchanged.
bytes encoded(const opentlv_document_t *document, const opentlv_document_node_t *node,
              const opentlv_fixed_format_t &format, size_t frames = 64, size_t spare = 3)
{
    const size_t size = measured(document, node, format);
    bytes output(size + spare, filler);
    std::vector<opentlv_frame_t> workspace(frames);
    size_t written = SIZE_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_encode(
                              document, node, &format, output.data(), output.size(),
                              workspace.empty() ? nullptr : workspace.data(), frames, &written));
    EXPECT_EQ(size, written);
    for (size_t i = size; i < output.size(); ++i) {
        EXPECT_EQ(filler, output[i]) << "byte " << i << " past the encoding";
    }
    output.resize(written < output.size() ? written : output.size());
    return output;
}

// Expect an encoding to fail with result, leaving every output byte
// unchanged. Only short output reports a count, the required size.
void expect_encode_error(opentlv_result_t result, const opentlv_document_t *document,
                         const opentlv_document_node_t *node, const opentlv_fixed_format_t &format,
                         size_t capacity, size_t frames, size_t reported = 12345)
{
    bytes output(capacity, filler);
    std::vector<opentlv_frame_t> workspace(frames);
    size_t written = 12345;
    EXPECT_EQ(result, opentlv_document_encode(document, node, &format,
                                              output.empty() ? nullptr : output.data(), capacity,
                                              workspace.empty() ? nullptr : workspace.data(),
                                              frames, &written));
    EXPECT_EQ(reported, written);
    EXPECT_EQ(bytes(capacity, filler), output);
}

TEST(DocumentEncode, EncodesTheDocumentedExampleAndEachSubtree)
{
    doc d(documented);
    const auto root = first(d.document, nullptr);
    const auto child = first(d.document, root);
    const auto empty = next(d.document, child);
    const auto last = next(d.document, root);
    EXPECT_EQ(documented.size(), measured(d.document, nullptr, one_byte));
    EXPECT_EQ(documented, encoded(d.document, nullptr, one_byte));
    // A node's encoding is its span of the document's encoding.
    EXPECT_EQ(bytes(documented.begin(), documented.begin() + 7),
              encoded(d.document, root, one_byte));
    EXPECT_EQ((bytes{0x01, 0x01, 0xAA}), encoded(d.document, child, one_byte));
    EXPECT_EQ((bytes{0x21, 0x00}), encoded(d.document, empty, one_byte));
    EXPECT_EQ((bytes{0x02, 0x00}), encoded(d.document, last, one_byte));
    // Primitive roots need no frames, and one frame holds the nested 21.
    EXPECT_EQ((bytes{0x02, 0x00}), encoded(d.document, last, one_byte, 0));
    EXPECT_EQ((bytes{0x21, 0x00}), encoded(d.document, empty, one_byte, 1));
}

TEST(DocumentEncode, StopsEachNestedSubtreeAtItsOwnEnd)
{
    // Root 20 holds 01 = AA, then 21, then 05 = DD, and root 06 = EE follows.
    // 21 holds 22, whose only child is 03 = BB, and then 04 = CC.
    const bytes nested{0x20, 0x10, 0x01, 0x01, 0xAA, 0x21, 0x08, 0x22, 0x03, 0x03, 0x01,
                       0xBB, 0x04, 0x01, 0xCC, 0x05, 0x01, 0xDD, 0x06, 0x01, 0xEE};
    doc d(nested);
    const auto root = first(d.document, nullptr);
    const auto middle = next(d.document, first(d.document, root));
    const auto inner = first(d.document, middle);
    const auto deepest = first(d.document, inner);
    const auto last = next(d.document, inner);
    const auto span = [&nested](size_t offset, size_t size) {
        return bytes(nested.begin() + offset, nested.begin() + offset + size);
    };
    EXPECT_EQ(nested, encoded(d.document, nullptr, one_byte));
    EXPECT_EQ(span(0, 18), encoded(d.document, root, one_byte));
    // 21 has siblings on both sides. Its encoding ends after 04 = CC, before 05.
    EXPECT_EQ(span(5, 10), encoded(d.document, middle, one_byte));
    // 22 is followed by 04, but climbing back from 03 ends at 22's END.
    EXPECT_EQ(span(7, 5), encoded(d.document, inner, one_byte));
    EXPECT_EQ(span(9, 3), encoded(d.document, deepest, one_byte));
    EXPECT_EQ(span(12, 3), encoded(d.document, last, one_byte));
    // The same spans with exactly the frames each subtree needs, which also
    // runs the depth pass, and with another length field.
    EXPECT_EQ(span(5, 10), encoded(d.document, middle, one_byte, 2));
    EXPECT_EQ(span(7, 5), encoded(d.document, inner, one_byte, 1));
    EXPECT_EQ((bytes{0x22, 0x04, 0x00, 0x03, 0x01, 0x00, 0xBB}),
              encoded(d.document, inner, two_little, 1));
}

TEST(DocumentEncode, EncodesAnEmptyDocumentWithoutABufferOrAWorkspace)
{
    doc d({});
    EXPECT_EQ(0U, measured(d.document, nullptr, eight_little));
    size_t written = SIZE_MAX;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_encode(d.document, nullptr, &one_byte, nullptr, 0,
                                                  nullptr, 0, &written));
    EXPECT_EQ(0U, written);
}

TEST(DocumentEncode, KeepsFlatRootsAndDuplicateTagsInOrder)
{
    const bytes flat{0x01, 0x01, 0xAA, 0x01, 0x00, 0x03, 0x02, 0xBB, 0xCC, 0x01, 0x01, 0xDD};
    doc d(flat, one_byte, 0);
    EXPECT_EQ(flat, encoded(d.document, nullptr, one_byte, 0));
    // The third 01 is encoded alone, after its duplicates.
    const auto third =
        next(d.document, next(d.document, next(d.document, first(d.document, nullptr))));
    EXPECT_EQ((bytes{0x01, 0x01, 0xDD}), encoded(d.document, third, one_byte, 0));
}

TEST(DocumentEncode, WritesTheLengthsOfEditedTrees)
{
    doc d(documented);
    const auto root = first(d.document, nullptr);
    const auto empty = next(d.document, first(d.document, root));
    const uint8_t t03 = 0x03, t22 = 0x22, payload[] = {0x11, 0x22, 0x33};
    // Insert 03 = 11 22 33 into 21, two levels below the root's length.
    const opentlv_element_t leaf{{&t03, 1}, {payload, sizeof payload}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(d.document, empty, nullptr, &leaf, nullptr));
    EXPECT_EQ(
        (bytes{0x20, 0x0A, 0x01, 0x01, 0xAA, 0x21, 0x05, 0x03, 0x03, 0x11, 0x22, 0x33, 0x02, 0x00}),
        encoded(d.document, nullptr, one_byte));
    // Replace 01 = AA with an empty constructed 22, before 21.
    const opentlv_element_t container{{&t22, 1}, {nullptr, 0}};
    const opentlv_document_node_t *replaced = nullptr;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_replace(d.document, first(d.document, root), &container, &replaced));
    EXPECT_EQ((bytes{0x20, 0x09, 0x22, 0x00, 0x21, 0x05, 0x03, 0x03, 0x11, 0x22, 0x33, 0x02, 0x00}),
              encoded(d.document, nullptr, one_byte));
    // Erase 21 with its child. The root keeps the empty 22.
    ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(d.document, next(d.document, replaced)));
    EXPECT_EQ((bytes{0x20, 0x02, 0x22, 0x00, 0x02, 0x00}), encoded(d.document, nullptr, one_byte));
    // Erase the first root, so the primitive root remains.
    ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(d.document, root));
    EXPECT_EQ((bytes{0x02, 0x00}), encoded(d.document, nullptr, one_byte, 0));
    expect_accounting(d.document);
}

TEST(DocumentEncode, WritesEachLengthInTheDestinationWidthAndByteOrder)
{
    // The documented tree in a document with two-byte big-endian lengths.
    const bytes source{0x20, 0x00, 0x07, 0x01, 0x00, 0x01, 0xAA,
                       0x21, 0x00, 0x00, 0x02, 0x00, 0x00};
    doc d(source, two_byte);
    EXPECT_EQ(source, encoded(d.document, nullptr, two_byte));
    EXPECT_EQ(documented, encoded(d.document, nullptr, one_byte));
    EXPECT_EQ((bytes{0x20, 0x07, 0x00, 0x01, 0x01, 0x00, 0xAA, 0x21, 0x00, 0x00, 0x02, 0x00, 0x00}),
              encoded(d.document, nullptr, two_little));
    EXPECT_EQ((bytes{0x20, 0x00, 0x00, 0x00, 0x0B, 0x01, 0x00, 0x00, 0x00, 0x01, 0xAA,
                     0x21, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00}),
              encoded(d.document, nullptr, four_byte));
    // Eight-byte little-endian lengths: every header takes nine bytes, so
    // root 20 holds 10 + 9 value bytes.
    bytes wide;
    const auto header = [&wide](uint8_t tag, uint8_t length) {
        wide.insert(wide.end(), {tag, length});
        wide.insert(wide.end(), 7, 0x00);
    };
    header(0x20, 0x13);
    header(0x01, 0x01);
    wide.push_back(0xAA);
    header(0x21, 0x00);
    header(0x02, 0x00);
    EXPECT_EQ(wide.size(), measured(d.document, nullptr, eight_little));
    EXPECT_EQ(wide, encoded(d.document, nullptr, eight_little));
    // A subtree is measured in the destination format too.
    const auto root = first(d.document, nullptr);
    EXPECT_EQ(28U, measured(d.document, root, eight_little));
    EXPECT_EQ(bytes(wide.begin(), wide.begin() + 28), encoded(d.document, root, eight_little));
}

TEST(DocumentEncode, RejectsALengthFieldTooNarrowForARootValue)
{
    // Root 20 holds a 253-byte payload, so its value is 255 bytes with
    // one-byte lengths and 256 with two-byte lengths. Root 21 holds a
    // 254-byte payload, so its value is 256 bytes with one-byte lengths.
    bytes input{0x20, 0x01, 0x00, 0x01, 0x00, 0xFD};
    input.resize(input.size() + 253, 0xEE);
    input.insert(input.end(), {0x21, 0x01, 0x01, 0x01, 0x00, 0xFE});
    input.resize(input.size() + 254, 0xEE);
    doc d(input, two_byte);
    const auto exact = first(d.document, nullptr);
    const auto over = next(d.document, exact);
    // The first root fits exactly: 255 value bytes after its header.
    EXPECT_EQ(257U, measured(d.document, exact, one_byte));
    ASSERT_EQ(257U, encoded(d.document, exact, one_byte).size());
    EXPECT_EQ(0xFF, encoded(d.document, exact, one_byte)[1]);
    // The second root's child fits, but the root's value is one byte too long.
    EXPECT_EQ(256U, measured(d.document, first(d.document, over), one_byte));
    size_t size = 99;
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_measure(d.document, over, &one_byte, &size));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_measure(d.document, nullptr, &one_byte, &size));
    EXPECT_EQ(99U, size);
    expect_encode_error(OPENTLV_ERR_INVALID_LENGTH, d.document, nullptr, one_byte, 2048, 64);
    // A primitive root of 256 bytes does not fit either.
    bytes primitive{0x03, 0x01, 0x00};
    primitive.resize(primitive.size() + 256, 0xEE);
    doc p(primitive, two_byte);
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_measure(p.document, nullptr, &one_byte, &size));
    EXPECT_EQ(primitive.size(), measured(p.document, nullptr, two_little));
}

TEST(DocumentEncode, RejectsAnEncodingLongerThanSIZE_MAX)
{
    // Roots with the widest length below size_t's width grow by one byte
    // each in size_t's width. Each root's value fits its length field.
    const size_t narrow = sizeof(size_t) - 1;
    const opentlv_fixed_format_t format{{1}, {narrow, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_fixed_format_t widest{{1}, {sizeof(size_t), OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const size_t value_limit = SIZE_MAX >> 8;
    const size_t roots = 256;
    for (const size_t total : {SIZE_MAX - roots, SIZE_MAX - roots + 1}) {
        SCOPED_TRACE(testing::Message() << "stored size " << total);
        doc d({}, format);
        const uint8_t t20 = 0x20;
        const opentlv_element_t container{{&t20, 1}, {nullptr, 0}};
        // Insert every root before growing any, so the size limit allows them.
        std::vector<const opentlv_document_node_t *> inserted(roots);
        for (auto &root : inserted) {
            ASSERT_EQ(OPENTLV_OK,
                      opentlv_document_insert(d.document, nullptr, nullptr, &container, &root));
        }
        size_t remaining = total - roots * (1 + narrow);
        for (const auto root : inserted) {
            const size_t extra = remaining < value_limit ? remaining : value_limit;
            fixture_grow(d.document, root, extra);
            remaining -= extra;
        }
        ASSERT_EQ(0U, remaining);
        EXPECT_EQ(total, measured(d.document, nullptr, format));
        size_t size = 99;
        const auto result = opentlv_document_measure(d.document, nullptr, &widest, &size);
        if (total == SIZE_MAX - roots) {
            EXPECT_EQ(OPENTLV_OK, result);
            EXPECT_EQ(SIZE_MAX, size);
        } else {
            EXPECT_EQ(OPENTLV_ERR_OVERFLOW, result);
            EXPECT_EQ(99U, size);
            // The size is checked before the capacity.
            expect_encode_error(OPENTLV_ERR_OVERFLOW, d.document, nullptr, widest, 0, 0);
        }
    }
}

TEST(DocumentEncode, ReportsTheRequiredSizeForShortOutputWithoutWriting)
{
    doc d(documented);
    for (size_t capacity = 0; capacity < documented.size(); ++capacity) {
        SCOPED_TRACE(testing::Message() << "capacity " << capacity);
        bytes output(capacity, filler);
        size_t written = 0;
        EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT,
                  opentlv_document_encode(d.document, nullptr, &one_byte,
                                          output.empty() ? nullptr : output.data(), capacity,
                                          nullptr, 0, &written));
        EXPECT_EQ(documented.size(), written);
        EXPECT_EQ(bytes(capacity, filler), output);
    }
    // The size in another format is reported for a subtree too.
    size_t written = 0;
    EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT,
              opentlv_document_encode(d.document, first(d.document, nullptr), &four_byte, nullptr,
                                      0, nullptr, 0, &written));
    EXPECT_EQ(16U, written);
    EXPECT_EQ(documented, encoded(d.document, nullptr, one_byte, 64, 0));
}

TEST(DocumentEncode, RejectsTooFewFramesBeforeWriting)
{
    // Root 20 holds 21, which holds 22 and then the empty 23 beside it.
    const bytes nested{0x20, 0x06, 0x21, 0x04, 0x22, 0x00, 0x23, 0x00, 0x02, 0x00};
    doc d(nested);
    const auto root = first(d.document, nullptr);
    // The document allows any depth, so a smaller workspace is checked first.
    expect_encode_error(OPENTLV_ERR_DEPTH, d.document, nullptr, one_byte, nested.size(), 0);
    expect_encode_error(OPENTLV_ERR_DEPTH, d.document, nullptr, one_byte, nested.size(), 2);
    EXPECT_EQ(nested, encoded(d.document, nullptr, one_byte, 3, 0));
    // A subtree needs frames only for its own levels.
    const auto inner = first(d.document, root);
    expect_encode_error(OPENTLV_ERR_DEPTH, d.document, inner, one_byte, 6, 1);
    EXPECT_EQ((bytes{0x21, 0x04, 0x22, 0x00, 0x23, 0x00}), encoded(d.document, inner, one_byte, 2));
    // The capacity is checked before the workspace.
    expect_encode_error(OPENTLV_ERR_BUFFER_TOO_SHORT, d.document, nullptr, one_byte, 9, 0, 10);
    // A document limited to three levels needs no more than three frames.
    doc limited(nested, one_byte, 3);
    EXPECT_EQ(nested, encoded(limited.document, nullptr, one_byte, 3, 0));
    expect_encode_error(OPENTLV_ERR_DEPTH, limited.document, nullptr, one_byte, nested.size(), 2);
}

TEST(DocumentEncode, RejectsArgumentsAndFormatsInTheDocumentedOrder)
{
    doc d(documented), other(documented);
    const auto root = first(d.document, nullptr);
    const auto foreign = first(other.document, nullptr);
    const opentlv_fixed_format_t invalid{{1}, {0, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_fixed_format_t wide_tag{{2}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_fixed_format_t huge_tag{{SIZE_MAX}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    uint8_t output[16];
    opentlv_frame_t frames[2];
    size_t size = 99;

    // Measuring: missing arguments, a foreign node, the format, the tag width.
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_measure(nullptr, root, &one_byte, &size));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_measure(d.document, foreign, nullptr, &size));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_measure(d.document, foreign, &invalid, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_measure(d.document, foreign, &huge_tag, &size));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_measure(d.document, root, &invalid, &size));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_document_measure(d.document, root, &huge_tag, &size));
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_measure(d.document, root, &wide_tag, &size));
    EXPECT_EQ(99U, size);

    // Encoding checks every pointer, including the buffers, before the node.
    size_t written = 99;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_encode(nullptr, root, &one_byte, output, 16, frames, 2, &written));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_encode(d.document, foreign, nullptr, output,
                                                            16, frames, 2, &written));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_encode(d.document, foreign, &invalid, output,
                                                            16, frames, 2, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_encode(d.document, foreign, &invalid, nullptr,
                                                            1, frames, 2, &written));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_encode(d.document, foreign, &invalid, output,
                                                            16, nullptr, 1, &written));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_encode(d.document, foreign, &huge_tag,
                                                               output, 16, frames, 2, &written));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_encode(d.document, root, &invalid, output, 16, frames, 2, &written));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_document_encode(d.document, root, &huge_tag, output, 16,
                                                            frames, 2, &written));
    EXPECT_EQ(
        OPENTLV_ERR_INVALID_TAG_SIZE,
        opentlv_document_encode(d.document, root, &wide_tag, nullptr, 0, nullptr, 0, &written));
    EXPECT_EQ(99U, written);
    // Each failure leaves the output and the workspace unwritten.
    expect_encode_error(OPENTLV_ERR_INVALID_ARG, d.document, foreign, one_byte, 16, 2);
    expect_encode_error(OPENTLV_ERR_INVALID_TAG_SIZE, d.document, nullptr, wide_tag, 16, 2);
}

TEST(DocumentEncode, NeverClassifiesAllocatesOrChangesTheDocument)
{
    doc d(documented);
    // Every tag now classifies as primitive, but the stored kinds still
    // frame the output, and the policy is never asked.
    d.classes.drift = true;
    const size_t calls = d.classes.calls;
    const auto requests = d.storage.requests;
    const auto releases = d.storage.releases;
    const auto live = d.storage.live;
    fixture_document_t before{};
    fixture_inspect_document(d.document, &before);
    EXPECT_EQ(documented, encoded(d.document, nullptr, one_byte));
    EXPECT_EQ(documented, encoded(d.document, nullptr, one_byte, 2));
    expect_encode_error(OPENTLV_ERR_DEPTH, d.document, nullptr, one_byte, 16, 1);
    EXPECT_EQ(13U, encoded(d.document, nullptr, two_little).size());
    EXPECT_EQ(calls, d.classes.calls);
    EXPECT_EQ(requests, d.storage.requests);
    EXPECT_EQ(releases, d.storage.releases);
    EXPECT_EQ(live, d.storage.live);
    fixture_document_t after{};
    fixture_inspect_document(d.document, &after);
    EXPECT_EQ(before.revision, after.revision);
    EXPECT_EQ(before.size, after.size);
    EXPECT_EQ(before.nodes, after.nodes);
    expect_accounting(d.document);
}

TEST(DocumentEncode, EncodesAThousandLevelsWithoutRecursion)
{
    // A chain of 1,000 constructed nodes with a payload at the bottom, in a
    // document with four-byte lengths, encoded with two-byte lengths.
    const size_t levels = 1000;
    doc d({}, four_byte);
    const uint8_t t20 = 0x20, t01 = 0x01, payload = 0xAA;
    const opentlv_element_t container{{&t20, 1}, {nullptr, 0}};
    const opentlv_element_t leaf{{&t01, 1}, {&payload, 1}};
    const opentlv_document_node_t *parent = nullptr;
    for (size_t i = 0; i < levels; ++i) {
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_document_insert(d.document, parent, nullptr, &container, &parent));
    }
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(d.document, parent, nullptr, &leaf, nullptr));
    // Each level's value holds the three-byte headers below it and the leaf.
    bytes expected;
    for (size_t i = 0; i < levels; ++i) {
        const size_t value = 3 * (levels - 1 - i) + 4;
        expected.insert(expected.end(), {0x20, static_cast<uint8_t>(value >> 8),
                                         static_cast<uint8_t>(value & 0xFF)});
    }
    expected.insert(expected.end(), {0x01, 0x00, 0x01, 0xAA});
    EXPECT_EQ(expected, encoded(d.document, nullptr, two_byte, levels));
    expect_encode_error(OPENTLV_ERR_DEPTH, d.document, nullptr, two_byte, expected.size(),
                        levels - 1);
    // The innermost container alone needs one frame.
    EXPECT_EQ(bytes(expected.end() - 7, expected.end()), encoded(d.document, parent, two_byte, 1));
}

} // namespace
