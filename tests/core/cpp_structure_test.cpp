#include <opentlv/core/structure.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <type_traits>
#include <utility>

namespace {

constexpr std::uint8_t bytes[] = {0x20, 0xab};
constexpr opentlv::event sample{opentlv::event_kind::begin, 3, 9, {{bytes, 1}, {bytes + 1, 1}}};
constexpr auto native_sample = opentlv::to_c(sample);
static_assert(native_sample.kind == OPENTLV_EVENT_KIND_BEGIN && native_sample.depth == 3 &&
              native_sample.offset == 9);
static_assert(native_sample.element.tag.data == bytes && native_sample.element.tag.size == 1);
static_assert(native_sample.element.value.data == bytes + 1 &&
              native_sample.element.value.size == 1);
constexpr auto round_trip = opentlv::from_c(native_sample);
static_assert(round_trip.kind == opentlv::event_kind::begin && round_trip.depth == 3 &&
              round_trip.offset == 9 && round_trip.element.value.data == bytes + 1);
static_assert(static_cast<int>(opentlv::event{}.kind) == 0);
static_assert(opentlv::to_c(opentlv::kind::constructed) == OPENTLV_KIND_CONSTRUCTED);
static_assert(opentlv::from_c(OPENTLV_KIND_PRIMITIVE) == opentlv::kind::primitive);
static_assert(opentlv::to_c(opentlv::event_kind::end) == OPENTLV_EVENT_KIND_END);
static_assert(opentlv::from_c(OPENTLV_EVENT_KIND_ELEMENT) == opentlv::event_kind::element);
static_assert(opentlv::to_c(opentlv::classifier{}).classify == nullptr);
static_assert(opentlv::to_c(opentlv::classifier{}).context == nullptr);

struct policy {
    opentlv::result operator()(opentlv::tag_view tag, opentlv::kind &role) noexcept
    {
        ++calls;
        last = tag;
        if (store) {
            const bool constructed = tag.size != 0 && tag.data[0] == 0x20;
            role = constructed ? opentlv::kind::constructed : opentlv::kind::primitive;
        }
        return code;
    }
    int calls = 0;
    bool store = true;
    opentlv::result code = opentlv::result::ok;
    opentlv::tag_view last{};
};

struct const_policy {
    opentlv::result operator()(opentlv::tag_view, opentlv::kind &role) const noexcept
    {
        role = opentlv::kind::constructed;
        return opentlv::result::ok;
    }
};

opentlv::result primitive_only(opentlv::tag_view, opentlv::kind &role) noexcept
{
    role = opentlv::kind::primitive;
    return opentlv::result::ok;
}

opentlv_result_t c_constructed(void *context, const opentlv_tag_t *, opentlv_kind_t *kind)
{
    ++*static_cast<int *>(context);
    *kind = OPENTLV_KIND_CONSTRUCTED;
    return OPENTLV_OK;
}

static_assert(std::is_constructible_v<opentlv::classifier, policy &>);
static_assert(std::is_constructible_v<opentlv::classifier, const const_policy &>);
static_assert(!std::is_constructible_v<opentlv::classifier, policy &&>);
static_assert(!std::is_constructible_v<opentlv::classifier, const const_policy &&>);
static_assert(!std::is_convertible_v<policy &, opentlv::classifier>);
static_assert(std::is_nothrow_copy_constructible_v<opentlv::classifier>);
static_assert(std::is_trivially_copyable_v<opentlv::classifier>);
static_assert(noexcept(opentlv::classify({}, {}, std::declval<opentlv::kind &>())));

TEST(CppStructure, ClassifiesThroughAPolicyObjectLikeC)
{
    policy state;
    const opentlv::classifier classifier{state};
    const auto native = opentlv::to_c(classifier);
    EXPECT_EQ(&state, native.context);
    for (const std::uint8_t first : {std::uint8_t{0x20}, std::uint8_t{0x01}}) {
        SCOPED_TRACE(static_cast<int>(first));
        const std::uint8_t tag[] = {first, 0x55};
        const opentlv_tag_t c_tag{tag, sizeof tag};
        opentlv_kind_t c_kind = OPENTLV_KIND_PRIMITIVE;
        ASSERT_EQ(OPENTLV_OK, opentlv_classifier_classify(&native, &c_tag, &c_kind));
        EXPECT_EQ(tag, state.last.data);
        EXPECT_EQ(sizeof tag, state.last.size);
        auto role = opentlv::kind::primitive;
        ASSERT_EQ(opentlv::result::ok, opentlv::classify(classifier, {tag, sizeof tag}, role));
        EXPECT_EQ(opentlv::from_c(c_kind), role);
    }
    EXPECT_EQ(4, state.calls);

    // The copy refers to the same policy.
    const auto copy = classifier;
    auto role = opentlv::kind::primitive;
    ASSERT_EQ(opentlv::result::ok, opentlv::classify(copy, {bytes, 1}, role));
    EXPECT_EQ(opentlv::kind::constructed, role);
    EXPECT_EQ(5, state.calls);
}

TEST(CppStructure, PassesPolicyErrorsThroughAndPreservesTheKind)
{
    policy state;
    const opentlv::classifier classifier{state};
    const struct {
        bool store;
        opentlv::result code;
        opentlv::result expected;
    } cases[] = {
        {true, opentlv::result::invalid_tag_size, opentlv::result::invalid_tag_size},
        {true, opentlv::result::depth, opentlv::result::depth},
        {true, opentlv::result::end, opentlv::result::invalid_arg},
        {false, opentlv::result::ok, opentlv::result::invalid_arg},
        {false, opentlv::result::nesting, opentlv::result::nesting},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(opentlv::result_string(entry.code));
        state.store = entry.store;
        state.code = entry.code;
        auto role = opentlv::kind::primitive;
        EXPECT_EQ(entry.expected, opentlv::classify(classifier, {bytes, 1}, role));
        EXPECT_EQ(opentlv::kind::primitive, role);
    }
    EXPECT_EQ(5, state.calls);

    const auto unknown = [](opentlv::tag_view, opentlv::kind &role) noexcept {
        role = static_cast<opentlv::kind>(7);
        return opentlv::result::ok;
    };
    auto role = opentlv::kind::constructed;
    EXPECT_EQ(opentlv::result::invalid_arg,
              opentlv::classify(opentlv::classifier{unknown}, {bytes, 1}, role));
    EXPECT_EQ(opentlv::kind::constructed, role);
}

TEST(CppStructure, RejectsMissingArgumentsLikeC)
{
    policy state;
    const opentlv::classifier classifier{state};
    auto role = opentlv::kind::constructed;
    EXPECT_EQ(opentlv::result::null_arg, opentlv::classify({}, {bytes, 1}, role));
    EXPECT_EQ(opentlv::result::null_arg, opentlv::classify(classifier, {nullptr, 1}, role));
    EXPECT_EQ(opentlv::kind::constructed, role);
    EXPECT_EQ(0, state.calls);
    // An empty tag is passed to the policy, which decides how to classify it.
    EXPECT_EQ(opentlv::result::ok, opentlv::classify(classifier, {nullptr, 0}, role));
    EXPECT_EQ(1, state.calls);
}

TEST(CppStructure, AcceptsConstPoliciesFunctionPointersAndCClassifiers)
{
    const const_policy constant;
    auto role = opentlv::kind::primitive;
    ASSERT_EQ(opentlv::result::ok,
              opentlv::classify(opentlv::classifier{constant}, {bytes, 1}, role));
    EXPECT_EQ(opentlv::kind::constructed, role);

    auto function = &primitive_only;
    ASSERT_EQ(opentlv::result::ok,
              opentlv::classify(opentlv::classifier{function}, {bytes, 1}, role));
    EXPECT_EQ(opentlv::kind::primitive, role);

    int calls = 0;
    const opentlv_classifier_t native{c_constructed, &calls};
    const auto wrapped = opentlv::from_c(native);
    EXPECT_EQ(native.classify, opentlv::to_c(wrapped).classify);
    EXPECT_EQ(native.context, opentlv::to_c(wrapped).context);
    ASSERT_EQ(opentlv::result::ok, opentlv::classify(wrapped, {bytes, 1}, role));
    EXPECT_EQ(opentlv::kind::constructed, role);
    EXPECT_EQ(1, calls);
}

} // namespace
