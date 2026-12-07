#include <opentlv/core/structure.h>

#include <gtest/gtest.h>

#include <cstring>

namespace {

// C++ cannot form a tlv_kind_t outside the enumerators' range, so the probe
// stores the raw int representation that a C callback could produce.
static_assert(sizeof(tlv_kind_t) == sizeof(int));

// Callback state that records each call and stores a configured outcome.
struct probe {
    tlv_result_t result = TLV_OK;
    bool store = true;
    int kind = TLV_KIND_PRIMITIVE;
    int calls = 0;
    const tlv_tag_t *tag = nullptr;
};

tlv_result_t classify_probe(void *context, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    auto &state = *static_cast<probe *>(context);
    ++state.calls;
    state.tag = tag;
    if (state.store) {
        std::memcpy(kind, &state.kind, sizeof *kind);
    }
    return state.result;
}

// The documented policy: one-byte tags 20 and 21 hold children.
tlv_result_t classify_containers(void *, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    const bool constructed = tag->size == 1 && (tag->data[0] == 0x20 || tag->data[0] == 0x21);
    *kind = constructed ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE;
    return TLV_OK;
}

} // namespace

TEST(CoreStructure, ClassifiesTagsWithTheCallerPolicy)
{
    const tlv_classifier_t classifier{classify_containers, nullptr};
    const uint8_t bytes[] = {0x20, 0x21, 0x01, 0x20};
    const struct {
        tlv_tag_t tag;
        tlv_kind_t kind;
    } cases[] = {
        {{bytes, 1}, TLV_KIND_CONSTRUCTED},
        {{bytes + 1, 1}, TLV_KIND_CONSTRUCTED},
        {{bytes + 2, 1}, TLV_KIND_PRIMITIVE},
        // The policy sees the whole tag, so 01 20 is not tag 20.
        {{bytes + 2, 2}, TLV_KIND_PRIMITIVE},
        {{nullptr, 0}, TLV_KIND_PRIMITIVE},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.tag.size);
        tlv_kind_t kind =
            entry.kind == TLV_KIND_PRIMITIVE ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE;
        ASSERT_EQ(TLV_OK, tlv_classify(&classifier, &entry.tag, &kind));
        EXPECT_EQ(entry.kind, kind);
    }
}

TEST(CoreStructure, PassesTheContextAndTheCallersTagDescriptor)
{
    probe state;
    state.kind = TLV_KIND_CONSTRUCTED;
    const tlv_classifier_t classifier{classify_probe, &state};
    const uint8_t byte = 0x7F;
    const tlv_tag_t tag{&byte, 1};
    tlv_kind_t kind = TLV_KIND_PRIMITIVE;
    ASSERT_EQ(TLV_OK, tlv_classify(&classifier, &tag, &kind));
    EXPECT_EQ(TLV_KIND_CONSTRUCTED, kind);
    EXPECT_EQ(1, state.calls);
    EXPECT_EQ(&tag, state.tag);

    // Classification is repeatable: a second call gives the same kind.
    ASSERT_EQ(TLV_OK, tlv_classify(&classifier, &tag, &kind));
    EXPECT_EQ(TLV_KIND_CONSTRUCTED, kind);
    EXPECT_EQ(2, state.calls);
}

TEST(CoreStructure, RejectsMissingArgumentsWithoutCallingThePolicy)
{
    probe state;
    const tlv_classifier_t classifier{classify_probe, &state};
    const tlv_classifier_t missing_callback{nullptr, &state};
    const uint8_t byte = 0x20;
    const tlv_tag_t tag{&byte, 1};
    const tlv_tag_t missing_bytes{nullptr, 1};
    tlv_kind_t kind = TLV_KIND_CONSTRUCTED;

    EXPECT_EQ(TLV_ERR_NULL_ARG, tlv_classify(nullptr, &tag, &kind));
    EXPECT_EQ(TLV_ERR_NULL_ARG, tlv_classify(&missing_callback, &tag, &kind));
    EXPECT_EQ(TLV_ERR_NULL_ARG, tlv_classify(&classifier, nullptr, &kind));
    EXPECT_EQ(TLV_ERR_NULL_ARG, tlv_classify(&classifier, &tag, nullptr));
    EXPECT_EQ(TLV_ERR_NULL_ARG, tlv_classify(&classifier, &missing_bytes, &kind));
    EXPECT_EQ(TLV_KIND_CONSTRUCTED, kind);
    EXPECT_EQ(0, state.calls);
}

TEST(CoreStructure, PassesPolicyErrorsThroughAndPreservesTheKind)
{
    // A policy may return any code, including one OpenTLV does not assign.
    const tlv_result_t errors[] = {TLV_ERR_INVALID_TAG_SIZE, TLV_ERR_DEPTH, TLV_ERR_NESTING,
                                   static_cast<tlv_result_t>(2)};
    for (const tlv_result_t error : errors) {
        SCOPED_TRACE(error);
        probe state;
        state.result = error;
        state.kind = TLV_KIND_PRIMITIVE; // Stored before failing; must not escape.
        const tlv_classifier_t classifier{classify_probe, &state};
        const uint8_t byte = 0x20;
        const tlv_tag_t tag{&byte, 1};
        tlv_kind_t kind = TLV_KIND_CONSTRUCTED;
        EXPECT_EQ(error, tlv_classify(&classifier, &tag, &kind));
        EXPECT_EQ(TLV_KIND_CONSTRUCTED, kind);
        EXPECT_EQ(1, state.calls);
    }
}

TEST(CoreStructure, RejectsEndAndUnreportedOrUnknownKinds)
{
    struct outcome {
        tlv_result_t result;
        bool store;
        int kind;
    };
    const outcome cases[] = {
        // TLV_END is reserved for the end of a reader's input.
        {TLV_END, true, TLV_KIND_PRIMITIVE},
        {TLV_OK, false, TLV_KIND_PRIMITIVE},
        {TLV_OK, true, 2},
        {TLV_OK, true, -1},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.result);
        probe state;
        state.result = entry.result;
        state.store = entry.store;
        state.kind = entry.kind;
        const tlv_classifier_t classifier{classify_probe, &state};
        const uint8_t byte = 0x20;
        const tlv_tag_t tag{&byte, 1};
        tlv_kind_t kind = TLV_KIND_CONSTRUCTED;
        EXPECT_EQ(TLV_ERR_INVALID_ARG, tlv_classify(&classifier, &tag, &kind));
        EXPECT_EQ(TLV_KIND_CONSTRUCTED, kind);
        EXPECT_EQ(1, state.calls);
    }
}
