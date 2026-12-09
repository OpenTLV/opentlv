#include <opentlv/core/size.h>

#include <gtest/gtest.h>

TEST(CoreSize, ConvertsRepresentableCountsToNative)
{
    static_assert(OPENTLV_SIZE_MAX == UINT64_MAX, "TLV byte counts span 64 bits");
    constexpr opentlv_size_t largest = SIZE_MAX < OPENTLV_SIZE_MAX ? SIZE_MAX : OPENTLV_SIZE_MAX;
    const opentlv_size_t counts[] = {0, 511, largest};
    for (const opentlv_size_t count : counts) {
        SCOPED_TRACE(count);
        size_t native = 42;
        ASSERT_EQ(OPENTLV_OK, opentlv_size_to_native(count, &native));
        EXPECT_EQ(count, native);
    }
}

#if SIZE_MAX < OPENTLV_SIZE_MAX
TEST(CoreSize, RejectsTheFirstUnrepresentableNativeCountAndPreservesOutput)
{
    constexpr opentlv_size_t too_large = static_cast<opentlv_size_t>(SIZE_MAX) + 1;
    size_t native = 42;
    EXPECT_EQ(OPENTLV_ERR_NATIVE_SIZE, opentlv_size_to_native(too_large, &native));
    EXPECT_EQ(42u, native);
}
#endif

#if defined(_M_IX86) || defined(__i386__)
TEST(CoreSize, RejectsUint64MaxOnX86)
{
    static_assert(sizeof(size_t) == 4, "The x86 test requires a four-byte size_t");
    size_t native = 42;
    EXPECT_EQ(OPENTLV_ERR_NATIVE_SIZE, opentlv_size_to_native(UINT64_MAX, &native));
    EXPECT_EQ(42u, native);
}
#elif defined(_M_X64) || (defined(__x86_64__) && !defined(__ILP32__))
TEST(CoreSize, ConvertsCountsAboveUint32MaxOnX64)
{
    static_assert(sizeof(size_t) == 8, "The x64 test requires an eight-byte size_t");
    const opentlv_size_t counts[] = {UINT64_C(0x100000000), UINT64_MAX};
    for (const opentlv_size_t count : counts) {
        SCOPED_TRACE(count);
        size_t native = 0;
        ASSERT_EQ(OPENTLV_OK, opentlv_size_to_native(count, &native));
        EXPECT_EQ(count, native);
    }
}
#endif

TEST(CoreSize, AddsCountsThroughTheLogicalLimit)
{
    const struct {
        opentlv_size_t left;
        opentlv_size_t right;
        opentlv_size_t expected;
    } sums[] = {
        {0, 0, 0},
        {UINT32_MAX, 1, UINT64_C(0x100000000)},
        {OPENTLV_SIZE_MAX - 1, 1, OPENTLV_SIZE_MAX},
        {OPENTLV_SIZE_MAX, 0, OPENTLV_SIZE_MAX},
    };
    for (const auto &entry : sums) {
        SCOPED_TRACE(testing::Message() << entry.left << " + " << entry.right);
        opentlv_size_t sum = 42;
        ASSERT_EQ(OPENTLV_OK, opentlv_size_add(entry.left, entry.right, &sum));
        EXPECT_EQ(entry.expected, sum);
    }
}

TEST(CoreSize, ReportsOverflowAndPreservesOutput)
{
    opentlv_size_t sum = 42;
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_size_add(OPENTLV_SIZE_MAX, 1, &sum));
    EXPECT_EQ(42u, sum);
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_size_add(2, OPENTLV_SIZE_MAX - 1, &sum));
    EXPECT_EQ(42u, sum);
}

TEST(CoreSize, RequiresAnOutputPointer)
{
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_size_to_native(0, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_size_add(0, 0, nullptr));
}
