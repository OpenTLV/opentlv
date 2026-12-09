#include <opentlv/core/structure.h>

#include <gtest/gtest.h>

#include <cstring>

namespace {

// C++ cannot form an opentlv_kind_t outside the enumerators' range, so the probe
// stores the raw int representation that a C callback could produce.
static_assert(sizeof(opentlv_kind_t) == sizeof(int));

// Callback state that records each call and stores a configured outcome.
struct probe {
    opentlv_result_t result = OPENTLV_OK;
    bool store = true;
    int kind = OPENTLV_KIND_PRIMITIVE;
    int calls = 0;
    const opentlv_tag_t *tag = nullptr;
};

opentlv_result_t classify_probe(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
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
opentlv_result_t classify_containers(void *, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    const bool constructed = tag->size == 1 && (tag->data[0] == 0x20 || tag->data[0] == 0x21);
    *kind = constructed ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

} // namespace

TEST(CoreStructure, ClassifiesTagsWithTheCallerPolicy)
{
    const opentlv_classifier_t classifier{classify_containers, nullptr};
    const uint8_t bytes[] = {0x20, 0x21, 0x01, 0x20};
    const struct {
        opentlv_tag_t tag;
        opentlv_kind_t kind;
    } cases[] = {
        {{bytes, 1}, OPENTLV_KIND_CONSTRUCTED},
        {{bytes + 1, 1}, OPENTLV_KIND_CONSTRUCTED},
        {{bytes + 2, 1}, OPENTLV_KIND_PRIMITIVE},
        // The policy sees the whole tag, so 01 20 is not tag 20.
        {{bytes + 2, 2}, OPENTLV_KIND_PRIMITIVE},
        {{nullptr, 0}, OPENTLV_KIND_PRIMITIVE},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.tag.size);
        opentlv_kind_t kind = entry.kind == OPENTLV_KIND_PRIMITIVE ? OPENTLV_KIND_CONSTRUCTED
                                                                   : OPENTLV_KIND_PRIMITIVE;
        ASSERT_EQ(OPENTLV_OK, opentlv_classifier_classify(&classifier, &entry.tag, &kind));
        EXPECT_EQ(entry.kind, kind);
    }
}

TEST(CoreStructure, PassesTheContextAndTheCallersTagDescriptor)
{
    probe state;
    state.kind = OPENTLV_KIND_CONSTRUCTED;
    const opentlv_classifier_t classifier{classify_probe, &state};
    const uint8_t byte = 0x7F;
    const opentlv_tag_t tag{&byte, 1};
    opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
    ASSERT_EQ(OPENTLV_OK, opentlv_classifier_classify(&classifier, &tag, &kind));
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind);
    EXPECT_EQ(1, state.calls);
    EXPECT_EQ(&tag, state.tag);

    // Classification is repeatable: a second call gives the same kind.
    ASSERT_EQ(OPENTLV_OK, opentlv_classifier_classify(&classifier, &tag, &kind));
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind);
    EXPECT_EQ(2, state.calls);
}

TEST(CoreStructure, RejectsMissingArgumentsWithoutCallingThePolicy)
{
    probe state;
    const opentlv_classifier_t classifier{classify_probe, &state};
    const opentlv_classifier_t missing_callback{nullptr, &state};
    const uint8_t byte = 0x20;
    const opentlv_tag_t tag{&byte, 1};
    const opentlv_tag_t missing_bytes{nullptr, 1};
    opentlv_kind_t kind = OPENTLV_KIND_CONSTRUCTED;

    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_classifier_classify(nullptr, &tag, &kind));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_classifier_classify(&missing_callback, &tag, &kind));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_classifier_classify(&classifier, nullptr, &kind));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_classifier_classify(&classifier, &tag, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_classifier_classify(&classifier, &missing_bytes, &kind));
    EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind);
    EXPECT_EQ(0, state.calls);
}

TEST(CoreStructure, PassesPolicyErrorsThroughAndPreservesTheKind)
{
    // A policy may return any code, including one OpenTLV does not assign.
    const opentlv_result_t errors[] = {OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_ERR_DEPTH,
                                       OPENTLV_ERR_NESTING, static_cast<opentlv_result_t>(2)};
    for (const opentlv_result_t error : errors) {
        SCOPED_TRACE(error);
        probe state;
        state.result = error;
        state.kind = OPENTLV_KIND_PRIMITIVE; // Stored before failing; must not escape.
        const opentlv_classifier_t classifier{classify_probe, &state};
        const uint8_t byte = 0x20;
        const opentlv_tag_t tag{&byte, 1};
        opentlv_kind_t kind = OPENTLV_KIND_CONSTRUCTED;
        EXPECT_EQ(error, opentlv_classifier_classify(&classifier, &tag, &kind));
        EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind);
        EXPECT_EQ(1, state.calls);
    }
}

TEST(CoreStructure, RejectsEndAndUnreportedOrUnknownKinds)
{
    struct outcome {
        opentlv_result_t result;
        bool store;
        int kind;
    };
    const outcome cases[] = {
        // OPENTLV_END is reserved for the end of a reader's input.
        {OPENTLV_END, true, OPENTLV_KIND_PRIMITIVE},
        {OPENTLV_OK, false, OPENTLV_KIND_PRIMITIVE},
        {OPENTLV_OK, true, 2},
        {OPENTLV_OK, true, -1},
    };
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.result);
        probe state;
        state.result = entry.result;
        state.store = entry.store;
        state.kind = entry.kind;
        const opentlv_classifier_t classifier{classify_probe, &state};
        const uint8_t byte = 0x20;
        const opentlv_tag_t tag{&byte, 1};
        opentlv_kind_t kind = OPENTLV_KIND_CONSTRUCTED;
        EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_classifier_classify(&classifier, &tag, &kind));
        EXPECT_EQ(OPENTLV_KIND_CONSTRUCTED, kind);
        EXPECT_EQ(1, state.calls);
    }
}
