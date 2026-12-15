#include <opentlv/core/result.hpp>

#include <gtest/gtest.h>

static_assert(noexcept(opentlv::category(opentlv::result::ok)));
static_assert(noexcept(opentlv::result_string(opentlv::result::ok)));

TEST(CoreResult, ClassifiesSuccess)
{
    EXPECT_EQ(OPENTLV_RESULT_CATEGORY_SUCCESS, opentlv_result_category(OPENTLV_OK));
}

TEST(CoreResult, ClassifiesAndDescribesEveryNamedResult)
{
    using opentlv::result;
    using opentlv::result_category;
    const struct {
        opentlv_result_t c_code;
        result cpp_code;
        opentlv_result_category_t c_category;
        result_category cpp_category;
    } cases[] = {
        {OPENTLV_OK, result::ok, OPENTLV_RESULT_CATEGORY_SUCCESS, result_category::success},
        {OPENTLV_END, result::end, OPENTLV_RESULT_CATEGORY_END, result_category::end},
        {OPENTLV_ERR_TRUNCATED, result::truncated, OPENTLV_RESULT_CATEGORY_TRUNCATED,
         result_category::truncated},
        {OPENTLV_ERR_INVALID_TAG_SIZE, result::invalid_tag_size,
         OPENTLV_RESULT_CATEGORY_MALFORMED_DATA, result_category::malformed_data},
        {OPENTLV_ERR_INVALID_LENGTH, result::invalid_length, OPENTLV_RESULT_CATEGORY_MALFORMED_DATA,
         result_category::malformed_data},
        {OPENTLV_ERR_NESTING, result::nesting, OPENTLV_RESULT_CATEGORY_MALFORMED_DATA,
         result_category::malformed_data},
        {OPENTLV_ERR_NULL_ARG, result::null_arg, OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT,
         result_category::invalid_argument},
        {OPENTLV_ERR_INVALID_ARG, result::invalid_arg, OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT,
         result_category::invalid_argument},
        {OPENTLV_ERR_ALLOCATION, result::allocation, OPENTLV_RESULT_CATEGORY_CAPACITY,
         result_category::capacity},
        {OPENTLV_ERR_LIMIT, result::limit, OPENTLV_RESULT_CATEGORY_CAPACITY,
         result_category::capacity},
        {OPENTLV_ERR_BUFFER_TOO_SHORT, result::buffer_too_short, OPENTLV_RESULT_CATEGORY_CAPACITY,
         result_category::capacity},
        {OPENTLV_ERR_DEPTH, result::depth, OPENTLV_RESULT_CATEGORY_CAPACITY,
         result_category::capacity},
        {OPENTLV_ERR_OVERFLOW, result::overflow, OPENTLV_RESULT_CATEGORY_RANGE,
         result_category::range},
        {OPENTLV_ERR_UNSUPPORTED, result::unsupported, OPENTLV_RESULT_CATEGORY_UNSUPPORTED,
         result_category::unsupported},
        {OPENTLV_ERR_CALLBACK, result::callback, OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT,
         result_category::invalid_argument},
        {OPENTLV_ERR_MALFORMED, result::malformed, OPENTLV_RESULT_CATEGORY_MALFORMED_DATA,
         result_category::malformed_data},
        {OPENTLV_ERR_NATIVE_SIZE, result::native_size, OPENTLV_RESULT_CATEGORY_RANGE,
         result_category::range},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.c_code);
        EXPECT_EQ(entry.cpp_code, opentlv::from_c(entry.c_code));
        EXPECT_EQ(entry.c_code, opentlv::to_c(entry.cpp_code));
        EXPECT_EQ(entry.c_category, opentlv_result_category(entry.c_code));
        EXPECT_EQ(entry.cpp_category, opentlv::category(entry.cpp_code));
        EXPECT_EQ(entry.cpp_category, opentlv::from_c(entry.c_category));
        EXPECT_EQ(entry.c_category, opentlv::to_c(entry.cpp_category));
        const char *message = opentlv_result_string(entry.c_code);
        ASSERT_NE(nullptr, message);
        EXPECT_STRNE("", message);
        EXPECT_STRNE("unknown result", message);
        EXPECT_EQ(message, opentlv::result_string(entry.cpp_code));
    }
}

TEST(CoreResult, ReturnsTheFallbackForUnassignedCodes)
{
    // Both a gap and a code above the last enumerator fit the C++ enum's range.
    const opentlv_result_t unassigned[] = {static_cast<opentlv_result_t>(2),
                                           static_cast<opentlv_result_t>(21)};
    const char *retained = opentlv_result_string(OPENTLV_END);
    for (const opentlv_result_t code : unassigned) {
        SCOPED_TRACE(code);
        EXPECT_EQ(OPENTLV_RESULT_CATEGORY_UNKNOWN, opentlv_result_category(code));
        EXPECT_STREQ("unknown result", opentlv_result_string(code));
        const auto cpp_code = opentlv::from_c(code);
        EXPECT_EQ(code, opentlv::to_c(cpp_code));
        EXPECT_EQ(opentlv::result_category::unknown, opentlv::category(cpp_code));
        EXPECT_EQ(opentlv_result_string(code), opentlv::result_string(cpp_code));
    }
    EXPECT_STREQ("end of input", retained);
}
