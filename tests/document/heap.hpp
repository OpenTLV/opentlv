#ifndef OPENTLV_TEST_DOCUMENT_HEAP_HPP
#define OPENTLV_TEST_DOCUMENT_HEAP_HPP

#include <opentlv/document/document.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>

namespace document_test {

// A caller-supplied allocator that records every outstanding block, can fail
// one chosen request and checks that each release matches an allocation.
struct heap {
    size_t requests = 0;       // Calls to allocate, including failed ones.
    size_t releases = 0;       // Calls to release.
    size_t fail_at = SIZE_MAX; // Zero-based request that returns null.
    size_t failures = 0;       // Requests that returned null.
    std::map<const void *, size_t> live;

    opentlv_allocator_t allocator() { return {allocate, release, this}; }

    static void *allocate(void *context, size_t size) noexcept
    {
        auto &self = *static_cast<heap *>(context);
        EXPECT_NE(0U, size);
        if (self.requests++ == self.fail_at) {
            ++self.failures;
            return nullptr;
        }
        void *block = std::malloc(size);
        EXPECT_NE(nullptr, block);
        if (block) {
            self.live.emplace(block, size);
        }
        return block;
    }

    static void release(void *context, void *block, size_t size) noexcept
    {
        auto &self = *static_cast<heap *>(context);
        ++self.releases;
        const auto found = self.live.find(block);
        if (found == self.live.end()) {
            ADD_FAILURE() << "released a block that is not outstanding: " << block;
            return;
        }
        EXPECT_EQ(found->second, size) << "release size of " << block;
        self.live.erase(found);
        std::free(block);
    }
};

// A classifier that counts its calls. Creation and destruction never call it.
inline opentlv_result_t count_classify(void *context, const opentlv_tag_t *, opentlv_kind_t *kind)
{
    ++*static_cast<size_t *>(context);
    *kind = OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

constexpr opentlv_fixed_format_t one_byte{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};

inline opentlv_document_options_t make_options(const opentlv_allocator_t *allocator,
                                               size_t *classified,
                                               const opentlv_fixed_format_t &format = one_byte)
{
    return {format, {count_classify, classified}, allocator, SIZE_MAX, SIZE_MAX, SIZE_MAX, 0};
}

} // namespace document_test

#endif // OPENTLV_TEST_DOCUMENT_HEAP_HPP
