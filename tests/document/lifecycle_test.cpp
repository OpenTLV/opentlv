#include "heap.hpp"

#include <opentlv/document/document.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

namespace {

using document_test::heap;
using document_test::make_options;

// An output that a failed call must leave unchanged. It is never dereferenced.
opentlv_document_t *unchanged_output()
{
    static int marker;
    return reinterpret_cast<opentlv_document_t *>(&marker);
}

TEST(DocumentCreate, CreatesAnEmptyDocumentWithTheDefaultAllocator)
{
    size_t classified = 0;
    const auto options = make_options(nullptr, &classified);
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));
    ASSERT_NE(nullptr, document);
    uint64_t revision = 99;
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &revision));
    EXPECT_EQ(0U, revision);
    opentlv_document_destroy(document);
    EXPECT_EQ(0U, classified);
}

TEST(DocumentCreate, UsesACopyOfTheCallersAllocatorAndContext)
{
    heap storage;
    size_t classified = 0;
    opentlv_document_t *first = nullptr, *second = nullptr;
    {
        // The records may expire once creation returns.
        auto allocator = storage.allocator();
        auto options = make_options(&allocator, &classified);
        ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &first));
        ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &second));
        allocator = {nullptr, nullptr, nullptr};
        options = {};
    }
    ASSERT_NE(nullptr, first);
    ASSERT_NE(first, second);
    EXPECT_EQ(2U, storage.requests);
    EXPECT_EQ(2U, storage.live.size());
    EXPECT_EQ(1U, storage.live.count(first));

    opentlv_document_destroy(first);
    EXPECT_EQ(1U, storage.releases);
    EXPECT_EQ(0U, storage.live.count(first));
    opentlv_document_destroy(second);
    EXPECT_EQ(2U, storage.releases);
    EXPECT_TRUE(storage.live.empty());
    EXPECT_EQ(0U, classified);
}

TEST(DocumentCreate, AcceptsEveryLimitIncludingZero)
{
    heap storage;
    size_t classified = 0;
    const auto allocator = storage.allocator();
    for (const size_t limit : {size_t{0}, size_t{1}, SIZE_MAX}) {
        auto options = make_options(&allocator, &classified);
        options.max_depth = limit;
        options.max_nodes = limit;
        options.max_size = limit;
        opentlv_document_t *document = nullptr;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document)) << limit;
        opentlv_document_destroy(document);
    }
    EXPECT_EQ(3U, storage.requests);
    EXPECT_TRUE(storage.live.empty());
}

TEST(DocumentCreate, RejectsMissingArgumentsBeforeAllocating)
{
    heap storage;
    size_t classified = 0;
    const auto allocator = storage.allocator();
    const auto valid = make_options(&allocator, &classified);
    opentlv_document_t *document = unchanged_output();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create(nullptr, &document));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create(&valid, nullptr));

    auto options = valid;
    options.classifier.classify = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create(&options, &document));
    // A missing callback takes precedence over an invalid format.
    options.format.identifier.size = 0;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create(&options, &document));

    for (const opentlv_allocator_t incomplete :
         {opentlv_allocator_t{nullptr, heap::release, &storage},
          opentlv_allocator_t{heap::allocate, nullptr, &storage}}) {
        options = valid;
        options.allocator = &incomplete;
        EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create(&options, &document));
        options.format.identifier.size = 0;
        EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create(&options, &document));
    }
    EXPECT_EQ(unchanged_output(), document);
    EXPECT_EQ(0U, storage.requests);
    EXPECT_EQ(0U, classified);
}

TEST(DocumentCreate, ValidatesTheFormatBeforeAllocating)
{
    heap storage;
    size_t classified = 0;
    const auto allocator = storage.allocator();
    const struct {
        opentlv_fixed_format_t format;
        opentlv_result_t result;
    } cases[] = {
        {{{0}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, OPENTLV_ERR_INVALID_ARG},
        {{{1}, {0, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, OPENTLV_ERR_INVALID_ARG},
        {{{1}, {9, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}}, OPENTLV_ERR_INVALID_ARG},
        {{{1}, {2, static_cast<opentlv_byte_order_t>(7)}}, OPENTLV_ERR_INVALID_ARG},
        {{{SIZE_MAX}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, OPENTLV_ERR_OVERFLOW},
        {{{SIZE_MAX - 7}, {8, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, OPENTLV_ERR_OVERFLOW},
    };
    opentlv_document_t *document = unchanged_output();
    for (const auto &check : cases) {
        const auto options = make_options(&allocator, &classified, check.format);
        EXPECT_EQ(check.result, opentlv_document_create(&options, &document))
            << check.format.identifier.size << " + " << check.format.length.size;
        EXPECT_EQ(unchanged_output(), document);
    }
    EXPECT_EQ(0U, storage.requests);

    // A header of exactly SIZE_MAX bytes is valid.
    const auto widest = make_options(&allocator, &classified,
                                     {{SIZE_MAX - 8}, {8, OPENTLV_BYTE_ORDER_LITTLE_ENDIAN}});
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&widest, &document));
    opentlv_document_destroy(document);
    EXPECT_EQ(1U, storage.requests);
    EXPECT_TRUE(storage.live.empty());
    EXPECT_EQ(0U, classified);
}

TEST(DocumentCreate, ReportsAFailedAllocationWithoutRetryingOrFallingBack)
{
    heap storage;
    storage.fail_at = 0;
    size_t classified = 0;
    const auto allocator = storage.allocator();
    const auto options = make_options(&allocator, &classified);
    opentlv_document_t *document = unchanged_output();
    EXPECT_EQ(OPENTLV_ERR_ALLOCATION, opentlv_document_create(&options, &document));
    EXPECT_EQ(unchanged_output(), document);
    EXPECT_EQ(1U, storage.requests);
    EXPECT_EQ(0U, storage.releases);
    EXPECT_TRUE(storage.live.empty());

    // The next request succeeds, so a retry by the caller can create the document.
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));
    EXPECT_EQ(2U, storage.requests);
    opentlv_document_destroy(document);
    EXPECT_TRUE(storage.live.empty());
    EXPECT_EQ(0U, classified);
}

TEST(DocumentDestroy, IgnoresANullDocument)
{
    opentlv_document_destroy(nullptr);
}

TEST(DocumentRevision, StartsAtZeroAndRejectsNullArguments)
{
    heap storage;
    size_t classified = 0;
    const auto allocator = storage.allocator();
    const auto options = make_options(&allocator, &classified);
    opentlv_document_t *document = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create(&options, &document));

    uint64_t revision = 77;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_revision(nullptr, &revision));
    EXPECT_EQ(77U, revision);
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_revision(document, nullptr));
    EXPECT_EQ(OPENTLV_OK, opentlv_document_revision(document, &revision));
    EXPECT_EQ(0U, revision);
    // Reading never allocates or releases.
    EXPECT_EQ(1U, storage.requests);
    EXPECT_EQ(0U, storage.releases);
    opentlv_document_destroy(document);
}

} // namespace
