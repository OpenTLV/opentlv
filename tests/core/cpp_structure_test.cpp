#include <opentlv/core/structure.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <type_traits>
#include <utility>

namespace {
namespace core = opentlv::core;

constexpr std::uint8_t bytes[] = {0x20, 0xab};
constexpr core::event sample{core::event_kind::begin, 3, 9, {{bytes, 1}, {bytes + 1, 1}}};
constexpr auto native_sample = core::to_c(sample);
static_assert(native_sample.kind == TLV_EVENT_BEGIN && native_sample.depth == 3 &&
              native_sample.offset == 9);
static_assert(native_sample.element.tag.data == bytes && native_sample.element.tag.size == 1);
static_assert(native_sample.element.value.data == bytes + 1 &&
              native_sample.element.value.size == 1);
constexpr auto round_trip = core::from_c(native_sample);
static_assert(round_trip.kind == core::event_kind::begin && round_trip.depth == 3 &&
              round_trip.offset == 9 && round_trip.element.value.data == bytes + 1);
static_assert(static_cast<int>(core::event{}.kind) == 0);
static_assert(core::to_c(core::kind::constructed) == TLV_KIND_CONSTRUCTED);
static_assert(core::from_c(TLV_KIND_PRIMITIVE) == core::kind::primitive);
static_assert(core::to_c(core::event_kind::end) == TLV_EVENT_END);
static_assert(core::from_c(TLV_EVENT_ELEMENT) == core::event_kind::element);
static_assert(core::to_c(core::classifier{}).classify == nullptr);
static_assert(core::to_c(core::classifier{}).context == nullptr);

struct policy {
    core::result operator()(core::tag_view tag, core::kind &role) noexcept
    {
        ++calls;
        last = tag;
        if (store) {
            const bool constructed = tag.size != 0 && tag.data[0] == 0x20;
            role = constructed ? core::kind::constructed : core::kind::primitive;
        }
        return code;
    }
    int calls = 0;
    bool store = true;
    core::result code = core::result::ok;
    core::tag_view last{};
};

struct const_policy {
    core::result operator()(core::tag_view, core::kind &role) const noexcept
    {
        role = core::kind::constructed;
        return core::result::ok;
    }
};

core::result primitive_only(core::tag_view, core::kind &role) noexcept
{
    role = core::kind::primitive;
    return core::result::ok;
}

tlv_result_t c_constructed(void *context, const tlv_tag_t *, tlv_kind_t *kind)
{
    ++*static_cast<int *>(context);
    *kind = TLV_KIND_CONSTRUCTED;
    return TLV_OK;
}

static_assert(std::is_constructible_v<core::classifier, policy &>);
static_assert(std::is_constructible_v<core::classifier, const const_policy &>);
static_assert(!std::is_constructible_v<core::classifier, policy &&>);
static_assert(!std::is_constructible_v<core::classifier, const const_policy &&>);
static_assert(!std::is_convertible_v<policy &, core::classifier>);
static_assert(std::is_nothrow_copy_constructible_v<core::classifier>);
static_assert(std::is_trivially_copyable_v<core::classifier>);
static_assert(noexcept(core::classify({}, {}, std::declval<core::kind &>())));

TEST(CppStructure, ClassifiesThroughAPolicyObjectLikeC)
{
    policy state;
    const core::classifier classifier{state};
    const auto native = core::to_c(classifier);
    EXPECT_EQ(&state, native.context);
    for (const std::uint8_t first : {std::uint8_t{0x20}, std::uint8_t{0x01}}) {
        SCOPED_TRACE(static_cast<int>(first));
        const std::uint8_t tag[] = {first, 0x55};
        const tlv_tag_t c_tag{tag, sizeof tag};
        tlv_kind_t c_kind = TLV_KIND_PRIMITIVE;
        ASSERT_EQ(TLV_OK, tlv_classify(&native, &c_tag, &c_kind));
        EXPECT_EQ(tag, state.last.data);
        EXPECT_EQ(sizeof tag, state.last.size);
        auto role = core::kind::primitive;
        ASSERT_EQ(core::result::ok, core::classify(classifier, {tag, sizeof tag}, role));
        EXPECT_EQ(core::from_c(c_kind), role);
    }
    EXPECT_EQ(4, state.calls);

    // The copy refers to the same policy.
    const auto copy = classifier;
    auto role = core::kind::primitive;
    ASSERT_EQ(core::result::ok, core::classify(copy, {bytes, 1}, role));
    EXPECT_EQ(core::kind::constructed, role);
    EXPECT_EQ(5, state.calls);
}

TEST(CppStructure, PassesPolicyErrorsThroughAndPreservesTheKind)
{
    policy state;
    const core::classifier classifier{state};
    const struct {
        bool store;
        core::result code;
        core::result expected;
    } cases[] = {
        {true, core::result::invalid_tag_size, core::result::invalid_tag_size},
        {true, core::result::depth, core::result::depth},
        {true, core::result::end, core::result::invalid_arg},
        {false, core::result::ok, core::result::invalid_arg},
        {false, core::result::nesting, core::result::nesting},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(core::result_string(entry.code));
        state.store = entry.store;
        state.code = entry.code;
        auto role = core::kind::primitive;
        EXPECT_EQ(entry.expected, core::classify(classifier, {bytes, 1}, role));
        EXPECT_EQ(core::kind::primitive, role);
    }
    EXPECT_EQ(5, state.calls);

    const auto unknown = [](core::tag_view, core::kind &role) noexcept {
        role = static_cast<core::kind>(7);
        return core::result::ok;
    };
    auto role = core::kind::constructed;
    EXPECT_EQ(core::result::invalid_arg,
              core::classify(core::classifier{unknown}, {bytes, 1}, role));
    EXPECT_EQ(core::kind::constructed, role);
}

TEST(CppStructure, RejectsMissingArgumentsLikeC)
{
    policy state;
    const core::classifier classifier{state};
    auto role = core::kind::constructed;
    EXPECT_EQ(core::result::null_arg, core::classify({}, {bytes, 1}, role));
    EXPECT_EQ(core::result::null_arg, core::classify(classifier, {nullptr, 1}, role));
    EXPECT_EQ(core::kind::constructed, role);
    EXPECT_EQ(0, state.calls);
    // An empty tag is passed to the policy, which decides how to classify it.
    EXPECT_EQ(core::result::ok, core::classify(classifier, {nullptr, 0}, role));
    EXPECT_EQ(1, state.calls);
}

TEST(CppStructure, AcceptsConstPoliciesFunctionPointersAndCClassifiers)
{
    const const_policy constant;
    auto role = core::kind::primitive;
    ASSERT_EQ(core::result::ok, core::classify(core::classifier{constant}, {bytes, 1}, role));
    EXPECT_EQ(core::kind::constructed, role);

    auto function = &primitive_only;
    ASSERT_EQ(core::result::ok, core::classify(core::classifier{function}, {bytes, 1}, role));
    EXPECT_EQ(core::kind::primitive, role);

    int calls = 0;
    const tlv_classifier_t native{c_constructed, &calls};
    const auto wrapped = core::from_c(native);
    EXPECT_EQ(native.classify, core::to_c(wrapped).classify);
    EXPECT_EQ(native.context, core::to_c(wrapped).context);
    ASSERT_EQ(core::result::ok, core::classify(wrapped, {bytes, 1}, role));
    EXPECT_EQ(core::kind::constructed, role);
    EXPECT_EQ(1, calls);
}

} // namespace
