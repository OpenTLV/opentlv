#include <opentlv/core/bytes.hpp>
#include <opentlv/core/diagnostic.hpp>
#include <opentlv/core/element.hpp>
#include <opentlv/core/length.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <type_traits>
#include <utility>

namespace {

static_assert(!std::is_convertible_v<opentlv::byte_view, opentlv::mutable_byte_view>);
static_assert(!std::is_convertible_v<opentlv::tag_view, opentlv::length_view>);
static_assert(!std::is_convertible_v<opentlv::length_view, opentlv::value_view>);
static_assert(!std::is_convertible_v<opentlv_element_t, opentlv::element_view>);
static_assert(!std::is_convertible_v<opentlv::element_view, opentlv_element_t>);
static_assert(std::is_same_v<decltype(opentlv::byte_view::data), const std::uint8_t *>);
static_assert(std::is_same_v<decltype(opentlv::mutable_byte_view::data), std::uint8_t *>);
static_assert(std::numeric_limits<opentlv::logical_size>::digits == 64);
static_assert(opentlv::to_c(opentlv::result::native_size) == OPENTLV_ERR_NATIVE_SIZE);
static_assert(opentlv::from_c(OPENTLV_END) == opentlv::result::end);
constexpr auto unassigned_result = static_cast<opentlv_result_t>(2);
static_assert(opentlv::to_c(opentlv::from_c(unassigned_result)) == unassigned_result);
static_assert(noexcept(opentlv::make_value_view(nullptr, 0,
                                                std::declval<opentlv::value_view &>())));
static_assert(noexcept(opentlv::from_c(opentlv_diagnostic_t{})));
static_assert(noexcept(opentlv::to_c(opentlv::diagnostic{})));
static_assert(opentlv::to_c(opentlv::diagnostic_field::none) == OPENTLV_DIAGNOSTIC_FIELD_NONE);
static_assert(opentlv::to_c(opentlv::diagnostic_field::tag) == OPENTLV_DIAGNOSTIC_FIELD_TAG);
static_assert(opentlv::to_c(opentlv::diagnostic_field::length) == OPENTLV_DIAGNOSTIC_FIELD_LENGTH);
static_assert(opentlv::to_c(opentlv::diagnostic_field::value) == OPENTLV_DIAGNOSTIC_FIELD_VALUE);
static_assert(opentlv::to_c(opentlv::diagnostic_field::element) ==
              OPENTLV_DIAGNOSTIC_FIELD_ELEMENT);

TEST(CppCore, RoundTripsDiagnosticFieldsAndFullWidthCounts)
{
    const opentlv_diagnostic_t native{OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_VALUE,
                                      std::numeric_limits<std::size_t>::max(),
                                      std::numeric_limits<std::uintmax_t>::max(),
                                      std::numeric_limits<std::uintmax_t>::max() - 1};
    const auto details = opentlv::from_c(native);
    EXPECT_EQ(opentlv::result::truncated, details.result);
    EXPECT_EQ(opentlv::diagnostic_field::value, details.field);
    EXPECT_EQ(native.offset, details.offset);
    EXPECT_EQ(native.required, details.required);
    EXPECT_EQ(native.available, details.available);

    const auto converted = opentlv::to_c(details);
    EXPECT_EQ(native.result, converted.result);
    EXPECT_EQ(native.field, converted.field);
    EXPECT_EQ(native.offset, converted.offset);
    EXPECT_EQ(native.required, converted.required);
    EXPECT_EQ(native.available, converted.available);
}

TEST(CppCore, CopiedDescriptorsKeepBorrowingTheOriginalStorage)
{
    const uint8_t bytes[] = {0xae, 1, 0x65};
    opentlv::element_view element;
    opentlv::length_view length;
    {
        const opentlv_element_t native{{bytes, 1}, {bytes + 2, 1}};
        const auto borrowed = opentlv::from_c(native);
        element = borrowed;
        length = opentlv::from_c(opentlv_length_t{bytes + 1, 1});
    }
    EXPECT_EQ(bytes, element.tag.data);
    EXPECT_EQ(1u, element.tag.size);
    EXPECT_EQ(bytes + 2, element.value.data);
    EXPECT_EQ(1u, element.value.size);
    EXPECT_EQ(bytes + 1, length.data);
    EXPECT_EQ(1u, length.size);

    const auto native_element = opentlv::to_c(element);
    const auto native_length = opentlv::to_c(length);
    EXPECT_EQ(bytes, native_element.tag.data);
    EXPECT_EQ(1u, native_element.tag.size);
    EXPECT_EQ(bytes + 2, native_element.value.data);
    EXPECT_EQ(1u, native_element.value.size);
    EXPECT_EQ(bytes + 1, native_length.data);
    EXPECT_EQ(1u, native_length.size);
}

TEST(CppCore, ValidatesBorrowedValuesAndPreservesTheDestinationOnFailure)
{
    const uint8_t byte = 0xab;
    const uint8_t previous[] = {0x34, 0x35};
    const opentlv_value_t inputs[] = {
        {&byte, 1},
        {nullptr, 0},
        {&byte + 1, 0},
        {nullptr, 1},
#if SIZE_MAX < OPENTLV_SIZE_MAX
        {&byte, static_cast<opentlv_size_t>(SIZE_MAX) + 1},
#endif
    };
    for (const auto &input : inputs) {
        opentlv::value_view view{previous, sizeof previous};
        opentlv_value_t native{previous, sizeof previous};
        const auto result = opentlv_value_init(input.data, input.size, &native);
        EXPECT_EQ(opentlv::from_c(result), opentlv::make_value_view(input.data, input.size, view));
        EXPECT_EQ(native.data, view.data);
        EXPECT_EQ(native.size, view.size);
        EXPECT_EQ(opentlv::from_c(opentlv_value_validate(&input)),
                  opentlv::validate(opentlv::from_c(input)));
    }
}

TEST(CppCore, ChecksLogicalAndNativeSizeLimits)
{
    constexpr auto maximum = std::numeric_limits<opentlv::logical_size>::max();
    opentlv::logical_size sum = 0;
    EXPECT_EQ(opentlv::result::ok, opentlv::size_add(maximum - 1, 1, sum));
    EXPECT_EQ(maximum, sum);
    EXPECT_EQ(opentlv::result::overflow, opentlv::size_add(maximum, 1, sum));
    EXPECT_EQ(maximum, sum);

    std::size_t native = 13;
    ASSERT_EQ(opentlv::result::ok, opentlv::size_to_native(0, native));
    EXPECT_EQ(0u, native);
    std::size_t c_size = 0;
    EXPECT_EQ(opentlv::from_c(opentlv_size_to_native(maximum, &c_size)),
              opentlv::size_to_native(maximum, native));
    EXPECT_EQ(c_size, native);

    const uint8_t byte = 0;
    const opentlv::value_view logical_view{&byte, maximum};
    const auto descriptor = opentlv::to_c(logical_view);
    EXPECT_EQ(maximum, descriptor.size);
    EXPECT_EQ(maximum, opentlv::from_c(descriptor).size);
    EXPECT_EQ(opentlv::from_c(opentlv_value_validate(&descriptor)),
              opentlv::validate(logical_view));
}

} // namespace
