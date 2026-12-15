#include "heap.hpp"

#include <opentlv/document/document.hpp>

#include <algorithm>
#include <array>
#include <future>
#include <vector>

namespace {
using namespace opentlv;

// A second identifier byte follows a high-bit tag. Decode accepts either
// length width, while the encoder uses the configured threshold and a trailer.
struct profile {
    unsigned threshold = 8;
    bool invert = false;
    size_t *measures = nullptr;
    bool require_child = false;

    result validate() const noexcept { return result::ok; }

    result classify(tag_view tag, kind &role) const noexcept
    {
        if (!tag.size || tag.size != (tag.data[0] & 0x80 ? 2u : 1u)) {
            return result::invalid_tag_size;
        }
        role = ((tag.data[0] == 0x20) != invert) ? kind::constructed : kind::primitive;
        return result::ok;
    }

    result decode(byte_view input, framing &out, format_diagnostic *) const noexcept
    {
        const size_t tag = input.data[0] & 0x80 ? 2 : 1;
        if (input.size <= tag) {
            return result::truncated;
        }
        const size_t prefix = tag + (input.data[tag] == 0xff ? 2 : 1);
        if (input.size < prefix || input.size - prefix <= input.data[prefix - 1]) {
            return result::truncated;
        }
        const size_t end = prefix + input.data[prefix - 1];
        if (input.data[end] != 0xee) {
            return result::malformed;
        }
        out = {end + 1,
               prefix,
               end,
               0,
               tag,
               tag,
               prefix - tag,
               1,
               input.data[0] == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE};
        return result::ok;
    }

    result measure(tag_view tag, logical_size value, std::optional<kind> role,
                   measurement &out) const noexcept
    {
        if (measures) {
            ++*measures;
        }
        if (value > 255 || (require_child && role == kind::constructed && !value)) {
            return result::invalid_length;
        }
        out = {tag.size + (value >= threshold ? 2u : 1u), value, 1};
        return result::ok;
    }

    result emit(tag_view tag, std::optional<kind>, const measurement &m, mutable_byte_view prefix,
                mutable_byte_view trailer, size_t &lead, size_t &tail) const noexcept
    {
        std::copy_n(tag.data, tag.size, prefix.data);
        prefix.data[tag.size] = 0xff;
        prefix.data[prefix.size - 1] = static_cast<uint8_t>(m.value);
        trailer.data[0] = 0xee;
        lead = prefix.size;
        tail = 1;
        return result::ok;
    }
};

constexpr auto capabilities = format_capability::decode | format_capability::classify |
                              format_capability::measure | format_capability::emit |
                              format_capability::structural_read |
                              format_capability::measured_begin;
constexpr uint8_t wire[] = {0x20, 0xff, 8, 0x20, 5, 0x81, 1, 0xff, 0, 0xee, 0xee, 0xee, 2, 0, 0xee};

struct DocumentFormat : testing::Test {
    profile policy;
    format home;
    document_test::heap heap;
    opentlv_allocator_t allocator = heap.allocator();
    opentlv_document_format_options_t options{};
    opentlv_document_t *tree = nullptr;
    opentlv_read_frame_t frames[2]{};

    void SetUp() override
    {
        ASSERT_EQ(result::ok, home.init<capabilities>(policy));
        options = {home.native(), {}, &allocator, 2, 4, 15, OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS};
    }

    void TearDown() override
    {
        opentlv_document_destroy(tree);
        EXPECT_TRUE(heap.live.empty());
    }

    const opentlv_document_node_t *first(const opentlv_document_node_t *parent = nullptr)
    {
        const opentlv_document_node_t *node = nullptr;
        EXPECT_EQ(OPENTLV_OK, opentlv_document_first_child(tree, parent, &node));
        return node;
    }

    void location(const opentlv_document_node_t *node, size_t start, size_t extent)
    {
        opentlv_document_source_span_t source{};
        ASSERT_EQ(OPENTLV_OK, opentlv_document_source_span(tree, node, &source));
        EXPECT_EQ(extent != 0, source.present != 0);
        EXPECT_EQ(start, source.location.offset);
        EXPECT_EQ(extent, source.location.size);
        opentlv_document_source_location_t span{};
        ASSERT_EQ(OPENTLV_OK, opentlv_document_source_location(tree, node, &span));
        EXPECT_EQ(start, span.offset);
        EXPECT_EQ(extent, span.size);
    }
};

TEST_F(DocumentFormat, NormalizesImportedSizesAndPropagatesHeaderTransitions)
{
    auto bytes = std::vector<uint8_t>(std::begin(wire), std::end(wire));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_parse_format(&options, bytes.data(), bytes.size(),
                                                        frames, 2, &tree));
    std::fill(bytes.begin(), bytes.end(), 0);
    const auto root = first(), inner = first(root), leaf = first(inner);
    location(root, 0, 12);
    location(inner, 3, 8);
    location(leaf, 5, 5);
    size_t size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, nullptr, nullptr, nullptr, &size));
    EXPECT_EQ(13u, size);
    const uint8_t canonical[] = {0x20, 7, 0x20, 4, 0x81, 1, 0, 0xee, 0xee, 0xee, 2, 0, 0xee};
    uint8_t encoded[sizeof canonical];
    opentlv_write_frame_t writers[2]{};
    opentlv_document_workspace_t home_workspace{nullptr, 0, nullptr, 0, writers, 2};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_encode_format(tree, nullptr, &options.format, &home_workspace,
                                             encoded, sizeof encoded, &size));
    EXPECT_EQ(sizeof canonical, size);
    EXPECT_TRUE(std::equal(std::begin(encoded), std::end(encoded), canonical));
    opentlv_element_t before{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_element(tree, root, &before));
    const uint8_t id[] = {0x81, 1}, value[] = {9, 10};
    const opentlv_tag_t tag{id, 2};
    const opentlv_document_node_t *found = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_find_child(tree, inner, nullptr, &tag, &found));
    ASSERT_EQ(leaf, found);
    opentlv_element_t replacement{tag, {value, 1}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace(tree, leaf, &replacement, &found));
    location(found, 0, 0);
    location(root, 0, 12);
    location(inner, 3, 8);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, nullptr, nullptr, nullptr, &size));
    EXPECT_EQ(15u, size);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, root, nullptr, nullptr, &size));
    EXPECT_EQ(12u, size);
    auto previous = found;
    replacement.value.size = 2;
    EXPECT_EQ(OPENTLV_ERR_LIMIT, opentlv_document_replace(tree, found, &replacement, &found));
    EXPECT_EQ(previous, found);
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(1u, revision);
    opentlv_element_t after{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_element(tree, root, &after));
    EXPECT_EQ(before.tag.data, after.tag.data);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_erase(tree, found));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, root, nullptr, nullptr, &size));
    EXPECT_EQ(6u, size);
}

TEST_F(DocumentFormat, PlansEachDestinationNodeOnceAndPreflightsTheEntireSelection)
{
    options.max_size = 13;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    ASSERT_EQ(5u, heap.requests);
    const auto requests = heap.requests;
    const auto root = first();
    const auto inner = first(root);
    format dest;
    size_t calls = 0;
    profile wider{1, false, &calls};
    ASSERT_EQ(result::ok, dest.init<capabilities>(wider));
    opentlv_document_measure_frame_t sums[2]{};
    opentlv_write_frame_t writers[2]{};
    size_t saved[2]{};
    opentlv_document_workspace_t work{sums, 2, saved, 2, writers, 2};
    std::array<uint8_t, 16> output;
    output.fill(0xcc);
    const auto sentinel = output;
    size_t size = 99;
    opentlv_document_requirements_t need{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_requirements(tree, root, &options.format, &need));
    EXPECT_EQ(0u, need.measure_frames);
    EXPECT_EQ(0u, need.constructed_sizes);
    EXPECT_EQ(2u, need.write_frames);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_requirements(tree, nullptr, &dest.native(), &need));
    EXPECT_EQ(2u, need.measure_frames);
    EXPECT_EQ(2u, need.constructed_sizes);
    EXPECT_EQ(2u, need.write_frames);
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_measure_format(tree, nullptr, &dest.native(), &work, &size));
    EXPECT_EQ(15u, size);
    EXPECT_EQ(4u, calls);
    --work.size_capacity;
    EXPECT_EQ(OPENTLV_ERR_DEPTH,
              opentlv_document_encode_format(tree, nullptr, &dest.native(), &work, output.data(),
                                             output.size(), &size));
    ++work.size_capacity;
    EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT,
              opentlv_document_encode_format(tree, nullptr, &dest.native(), &work, output.data(),
                                             14, &size));
    EXPECT_EQ(15u, size);
    EXPECT_EQ(sentinel, output);
    format fixed;
    ASSERT_EQ(result::ok, fixed.init({{1}, {1, byte_order::big_endian}}));
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_encode_format(tree, nullptr, &fixed.native(), &work, output.data(),
                                             output.size(), &size));
    profile inverted{1, true};
    format incompatible;
    ASSERT_EQ(result::ok, incompatible.init<capabilities>(inverted));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_encode_format(tree, nullptr, &incompatible.native(), &work,
                                             output.data(), output.size(), &size));
    EXPECT_EQ(sentinel, output);
    EXPECT_EQ(15u, size);
    const uint8_t expected[] = {0x20, 0xff, 8,    0x20, 0xff, 4, 0x81, 1,
                                0,    0xee, 0xee, 0xee, 2,    0, 0xee};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_encode_format(tree, nullptr, &dest.native(), &work,
                                                         output.data(), output.size(), &size));
    EXPECT_EQ(sizeof expected, size);
    EXPECT_TRUE(std::equal(std::begin(expected), std::end(expected), output.begin()));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_encode_format(tree, inner, &dest.native(), &work,
                                                         output.data(), output.size(), &size));
    EXPECT_EQ(8u, size);
    EXPECT_TRUE(std::equal(expected + 3, expected + 11, output.begin()));
    EXPECT_EQ(requests, heap.requests);
}

TEST_F(DocumentFormat, KeepsThePeakWorkspaceAcrossSiblingContainers)
{
    const uint8_t input[] = {0x20, 3, 0x20, 0, 0xee, 0xee, 0x20, 0, 0xee};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, input, sizeof input, frames, 2, &tree));
    format fixed;
    ASSERT_EQ(result::ok, fixed.init({{1}, {1, byte_order::big_endian}}));
    opentlv_document_requirements_t need{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_requirements(tree, nullptr, &fixed.native(), &need));
    EXPECT_EQ(2u, need.measure_frames);
    EXPECT_EQ(2u, need.write_frames);
    EXPECT_EQ(3u, need.constructed_sizes);

    opentlv_document_measure_frame_t sums[2]{};
    opentlv_write_frame_t writers[2]{};
    size_t saved[3]{};
    const opentlv_document_workspace_t work{sums, 2, saved, 3, writers, 2};
    const std::array<uint8_t, 6> expected{0x20, 2, 0x20, 0, 0x20, 0};
    std::array<uint8_t, 6> output{};
    size_t measured = 0, written = 0;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_measure_format(tree, nullptr, &fixed.native(), &work, &measured));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_encode_format(tree, nullptr, &fixed.native(), &work,
                                                         output.data(), output.size(), &written));
    EXPECT_EQ(expected.size(), measured);
    EXPECT_EQ(measured, written);
    EXPECT_EQ(expected, output);
}

TEST_F(DocumentFormat, FixedWireEditsUseTheSurvivingAncestorsLengthLimit)
{
    options.classifier = {[](void *, const opentlv_tag_t *tag, opentlv_kind_t *kind) {
                              *kind = tag->data[0] == 0x20 ? OPENTLV_KIND_CONSTRUCTED
                                                           : OPENTLV_KIND_PRIMITIVE;
                              return OPENTLV_OK;
                          },
                          nullptr};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&options.format, &document_test::one_byte));
    options.max_size = 512;
    const uint8_t input[] = {0x20, 2, 0x20, 0};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, input, sizeof input, frames, 2, &tree));
    const auto root = first(), inner = first(root);
    const opentlv_document_node_t *node = root;
    const opentlv_element_t wrong_width{{input, 2}, {}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_insert_constructed_format(tree, nullptr, nullptr, &wrong_width,
                                                         frames, 2, &node));
    const opentlv_element_t empty_container{{input, 1}, {}};
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_document_insert_constructed_format(
                                     tree, inner, nullptr, &empty_container, frames, 2, &node));
#if SIZE_MAX < OPENTLV_SIZE_MAX
    const opentlv_element_t too_large{{input, 1}, {input, opentlv_size_t{SIZE_MAX} + 1}};
    EXPECT_EQ(OPENTLV_ERR_NATIVE_SIZE, opentlv_document_insert_constructed_format(
                                           tree, root, nullptr, &too_large, frames, 2, &node));
#endif
    // The leaf fits the inner container exactly, but the outer value would be 257.
    std::vector<uint8_t> leaf(255, 0xab);
    leaf[0] = 1;
    leaf[1] = 253;
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_insert_subtree_format(tree, inner, nullptr, leaf.data(), leaf.size(),
                                                     frames, 2, &node));
    EXPECT_EQ(root, node);
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(0u, revision);

    leaf.resize(253);
    leaf[1] = 251;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_subtree_format(tree, inner, nullptr, leaf.data(),
                                                                 leaf.size(), frames, 2, &node));
    EXPECT_EQ(node, first(inner));
    std::vector<uint8_t> expected{0x20, 255, 0x20, 253};
    expected.insert(expected.end(), leaf.begin(), leaf.end());
    std::vector<uint8_t> output(expected.size());
    opentlv_write_frame_t writers[2]{};
    opentlv_document_workspace_t work{nullptr, 0, nullptr, 0, writers, 2};
    size_t written = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_encode_format(tree, nullptr, nullptr, &work,
                                                         output.data(), output.size(), &written));
    EXPECT_EQ(expected.size(), written);
    EXPECT_EQ(expected, output);
}

TEST_F(DocumentFormat, BuilderCanRetryAfterDepthSizeAndAllocationErrors)
{
    options.max_depth = 2;
    options.max_size = 9;
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create_format(&options, &builder));
    const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{wire, 1}, {}}};
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    opentlv_event_t leaf{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{wire + 12, 1}, {}}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_add_source(builder, &end, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &begin, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &begin, nullptr));
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_document_builder_add_source(builder, &begin, nullptr));
    leaf.element.value = {wire, 5};
    EXPECT_EQ(OPENTLV_ERR_LIMIT, opentlv_document_builder_add_source(builder, &leaf, nullptr));
    leaf.element.value = {};
    heap.fail_at = heap.requests;
    EXPECT_EQ(OPENTLV_ERR_ALLOCATION, opentlv_document_builder_add_source(builder, &leaf, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &leaf, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &end, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &end, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &tree));
    opentlv_document_builder_destroy(builder);
    size_t size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, nullptr, nullptr, nullptr, &size));
    EXPECT_EQ(9u, size);
}

TEST_F(DocumentFormat, RejectsUnrepresentableSemanticAndWireContainersWithoutPublishing)
{
    policy.require_child = true;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    const uint8_t bytes[] = {0x20, 0, 0xee};
    const opentlv_element_t empty{{bytes, 1}, {}};
    const opentlv_document_node_t *node = nullptr;
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_insert(tree, nullptr, nullptr, &empty, &node));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, opentlv_document_insert_constructed_format(
                                              tree, nullptr, nullptr, &empty, frames, 2, &node));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_insert_subtree_format(tree, nullptr, nullptr, bytes, sizeof bytes,
                                                     frames, 2, &node));
    EXPECT_EQ(nullptr, node);
    EXPECT_EQ(1u, heap.live.size());
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(0u, revision);
}

TEST_F(DocumentFormat, WireAndSemanticImportsRejectTheSameClassifierErrors)
{
    options.classifier = {[](void *, const opentlv_tag_t *tag, opentlv_kind_t *kind) {
                              if (tag->data[0] == 0x7f) {
                                  return OPENTLV_ERR_MALFORMED;
                              }
                              *kind = OPENTLV_KIND_CONSTRUCTED;
                              return OPENTLV_OK;
                          },
                          nullptr};
    const uint8_t input[] = {0x20, 0, 0xee};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, input, sizeof input, frames, 2, &tree));
    const auto root = first();
    const opentlv_document_node_t *out = root;
    uint8_t bytes[] = {2, 0, 0xee};
    const opentlv_element_t element{{bytes, 1}, {}};
    for (const uint8_t tag : std::array<uint8_t, 2>{2, 0x7f}) {
        bytes[0] = tag;
        const auto error = tag == 2 ? OPENTLV_ERR_INVALID_ARG : OPENTLV_ERR_MALFORMED;
        EXPECT_EQ(error, opentlv_document_insert_subtree_format(tree, root, nullptr, bytes,
                                                                sizeof bytes, frames, 2, &out));
        EXPECT_EQ(error, opentlv_document_replace_constructed_format(tree, root, &element, frames,
                                                                     2, &out));
        EXPECT_EQ(root, out);
        EXPECT_EQ(root, first());
        EXPECT_EQ(nullptr, first(root));
    }
    const uint8_t truncated_child[] = {0x20, 1, 0x81, 0xee};
    EXPECT_EQ(OPENTLV_ERR_NESTING,
              opentlv_document_insert_subtree_format(tree, nullptr, nullptr, truncated_child,
                                                     sizeof truncated_child, frames, 2, &out));
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(0u, revision);
    EXPECT_EQ(2u, heap.live.size());
}

TEST_F(DocumentFormat, RejectsInvalidEmitterResultsWithoutPublishingTheWrittenCount)
{
    enum class fault { callback, prefix, trailer };
    struct faulty_profile : profile {
        fault failure{};
        result emit(tag_view, std::optional<kind>, const measurement &, mutable_byte_view prefix,
                    mutable_byte_view trailer, size_t &lead, size_t &tail) const noexcept
        {
            lead = failure == fault::prefix ? 0 : prefix.size;
            tail = failure == fault::trailer ? 0 : trailer.size;
            return failure == fault::callback ? result::invalid_arg : result::ok;
        }
    };
    const uint8_t primitive[] = {2, 0, 0xee};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_parse_format(&options, primitive, sizeof primitive,
                                                        nullptr, 0, &tree));
    for (auto fault_case : {fault::callback, fault::prefix, fault::trailer}) {
        faulty_profile broken;
        broken.failure = fault_case;
        format dest;
        ASSERT_EQ(result::ok, dest.init<capabilities>(broken));
        uint8_t output[sizeof primitive]{};
        size_t written = 91;
        EXPECT_EQ(OPENTLV_ERR_CALLBACK,
                  opentlv_document_encode_format(tree, nullptr, &dest.native(), nullptr, output,
                                                 sizeof output, &written));
        EXPECT_EQ(91u, written);
    }
}

TEST_F(DocumentFormat, ParseAndBuilderApplyTheFinalContainerFramingToTheSizeLimit)
{
    const uint8_t empty[] = {0x20, 0, 0xee};
    const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{empty, 1}, {}}};
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    options.max_size = sizeof empty - 1;
    EXPECT_EQ(OPENTLV_ERR_LIMIT,
              opentlv_document_parse_format(&options, empty, sizeof empty, frames, 2, &tree));
    EXPECT_EQ(nullptr, tree);
    EXPECT_TRUE(heap.live.empty());
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create_format(&options, &builder));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &begin, nullptr));
    EXPECT_EQ(OPENTLV_ERR_LIMIT, opentlv_document_builder_add_source(builder, &end, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(builder, &tree));
    EXPECT_EQ(nullptr, tree);
    opentlv_document_builder_destroy(builder);
    EXPECT_TRUE(heap.live.empty());
    options.max_size = sizeof empty;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, empty, sizeof empty, frames, 2, &tree));
    location(first(), 0, sizeof empty);
}

TEST_F(DocumentFormat, ADecodablePrimitiveCanBeUnrepresentableInItsHomeEncoding)
{
    struct restricted : profile {
        result measure(tag_view tag, logical_size value, std::optional<kind> role,
                       measurement &out) const noexcept
        {
            if (role == kind::primitive && value == 0)
                return result::invalid_length;
            return profile::measure(tag, value, role, out);
        }
    };
    static const restricted codec;
    format home_format;
    ASSERT_EQ(result::ok, home_format.init<capabilities>(codec));
    options.format = home_format.native();
    const uint8_t empty[] = {2, 0, 0xee};
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_parse_format(&options, empty, sizeof empty, nullptr, 0, &tree));
    EXPECT_TRUE(heap.live.empty());
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create_format(&options, &builder));
    opentlv_event_t event{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{empty, 1}, {}}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_builder_add_source(builder, &event, nullptr));
    event.element.value = {empty, 1};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &event, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &tree));
    opentlv_document_builder_destroy(builder);
    size_t size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, nullptr, nullptr, nullptr, &size));
    EXPECT_EQ(4u, size);
}

TEST_F(DocumentFormat, BuilderAndSemanticImportValidateTagsBeforePublishing)
{
    options.classifier = {[](void *, const opentlv_tag_t *, opentlv_kind_t *kind) {
                              *kind = OPENTLV_KIND_CONSTRUCTED;
                              return OPENTLV_OK;
                          },
                          nullptr};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create_format(&options, &builder));
    const auto requests = heap.requests;
    const uint8_t wide[] = {0x81, 1};
    const opentlv_tag_t tags[] = {{nullptr, 1}, {nullptr, 0}, {wide, 1}, {wide, 2}};
    const opentlv_result_t expected[] = {OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_TAG_SIZE,
                                         OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_ERR_INVALID_ARG};
    for (size_t i = 0; i < std::size(tags); ++i) {
        const opentlv_element_t element{tags[i], {}};
        const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, element};
        EXPECT_EQ(expected[i], opentlv_document_builder_add_source(builder, &begin, nullptr));
        EXPECT_EQ(expected[i], opentlv_document_insert_constructed_format(
                                   tree, nullptr, nullptr, &element, nullptr, 0, nullptr));
    }
    EXPECT_EQ(requests, heap.requests);
    const opentlv_element_t valid{{wire, 1}, {}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed_format(tree, nullptr, nullptr, &valid,
                                                                     nullptr, 0, nullptr));
    const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, valid};
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &begin));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add(builder, &end));
    opentlv_document_t *built = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &built));
    opentlv_document_builder_destroy(builder);
    opentlv_document_destroy(built);
}

TEST_F(DocumentFormat, DiscardsAStagedLeafWhenItsParentOrDocumentCannotGrow)
{
    const uint8_t input[] = {0x20, 3, 1, 0, 0xee, 0xee};
    const uint8_t small[] = {2, 0, 0xee};
    std::array<uint8_t, 255> large{};
    large[0] = 2;
    large[1] = 252;
    large.back() = 0xee;
    // The staged large leaf occupies 256 bytes in its home encoding.
    options.max_size = 256;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, input, sizeof input, frames, 2, &tree));
    const auto root = first(), old = first(root);
    const auto live = heap.live;
    const opentlv_document_node_t *out = old;
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_insert_subtree_format(tree, root, nullptr, large.data(),
                                                     large.size(), nullptr, 0, &out));
    // The same staged leaf is representable as a root, but the existing roots occupy six bytes.
    EXPECT_EQ(OPENTLV_ERR_LIMIT,
              opentlv_document_insert_subtree_format(tree, nullptr, nullptr, large.data(),
                                                     large.size(), nullptr, 0, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert_subtree_format(tree, old, nullptr, small, sizeof small,
                                                     nullptr, 0, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert_subtree_format(tree, nullptr, old, small, sizeof small,
                                                     nullptr, 0, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_insert_subtree_format(tree, root, nullptr, nullptr, sizeof small,
                                                     nullptr, 0, &out));
    EXPECT_EQ(old, out);
    EXPECT_EQ(old, first(root));
    EXPECT_EQ(live, heap.live);
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(0u, revision);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_subtree_format(tree, root, nullptr, small,
                                                                 sizeof small, nullptr, 0, &out));
    EXPECT_NE(old, out);
}

TEST_F(DocumentFormat, ReplacesANestedWireSubtreeBetweenSurvivingSiblings)
{
    const uint8_t input[] = {0x20, 10, 1, 0, 0xee, 0x81, 1, 0, 0xee, 3, 0, 0xee, 0xee};
    options.max_size = 32;
    options.max_nodes = 6;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, input, sizeof input, frames, 2, &tree));
    const auto root = first(), earlier = first(root);
    const opentlv_tag_t tag{input + 5, 2};
    const opentlv_document_node_t *middle = nullptr, *later = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_find_child(tree, root, nullptr, &tag, &middle));
    ASSERT_NE(nullptr, middle);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_next_sibling(tree, middle, &later));
    ASSERT_NE(nullptr, later);
    const opentlv_element_t container{{input, 1}, {input + 2, 7}};
    const opentlv_document_node_t *replacement = middle;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace_constructed_format(
                                        tree, middle, &container, nullptr, 1, &replacement));
    EXPECT_EQ(middle, replacement);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed_format(tree, middle, &container,
                                                                      nullptr, 0, &replacement));
    EXPECT_EQ(earlier, first(root));
    const opentlv_document_node_t *next = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_next_sibling(tree, earlier, &next));
    EXPECT_EQ(replacement, next);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_prev_sibling(tree, later, &next));
    EXPECT_EQ(replacement, next);
    location(later, 9, 3);
    const opentlv_element_t empty{{input, 1}, {}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed_format(tree, replacement, &empty,
                                                                      nullptr, 0, &replacement));
    size_t size = 0;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, root, nullptr, nullptr, &size));
    EXPECT_EQ(13u, size);
}

TEST_F(DocumentFormat, ReadsConcurrentlyWithIndependentWorkspaces)
{
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    format dest;
    profile wider{1};
    ASSERT_EQ(result::ok, dest.init<capabilities>(wider));
    const auto requests = heap.requests;
    const auto task = [this, &dest]() {
        opentlv_document_measure_frame_t sums[2]{};
        opentlv_write_frame_t writers[2]{};
        size_t saved[2]{};
        opentlv_document_workspace_t work{sums, 2, saved, 2, writers, 2};
        std::array<uint8_t, 15> output{};
        size_t measured = 0, written = 0;
        for (unsigned iteration = 0; iteration < 100; ++iteration) {
            if (opentlv_document_measure_format(tree, nullptr, &dest.native(), &work, &measured) !=
                    OPENTLV_OK ||
                opentlv_document_encode_format(tree, nullptr, &dest.native(), &work, output.data(),
                                               output.size(), &written) != OPENTLV_OK ||
                measured != written || written != output.size()) {
                return false;
            }
        }
        return true;
    };
    auto other = std::async(std::launch::async, task);
    EXPECT_TRUE(task());
    EXPECT_TRUE(other.get());
    EXPECT_EQ(requests, heap.requests);
}

TEST_F(DocumentFormat, PreservesOutputsForMissingCapabilitiesAndAnIncompatibleFinalRoot)
{
    format limited;
    ASSERT_EQ(result::ok,
              limited.init<format_capability::measure | format_capability::classify>(policy));
    options.format = limited.native();
    ASSERT_EQ(OPENTLV_ERR_UNSUPPORTED,
              opentlv_document_parse_format(&options, nullptr, 0, nullptr, 0, &tree));
    ASSERT_EQ(nullptr, tree);
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    const uint8_t ids[] = {1, 0x20};
    const opentlv_element_t one{{ids, 1}, {}}, two{{ids + 1, 1}, {}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, nullptr, nullptr, &one, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, nullptr, nullptr, &two, nullptr));
    size_t written = 99;
    uint8_t output[12];
    std::fill_n(output, sizeof output, 0xcc);
    EXPECT_EQ(OPENTLV_ERR_UNSUPPORTED,
              opentlv_document_encode_format(tree, nullptr, nullptr, nullptr, output, sizeof output,
                                             &written));
    // The final root is too wide for this destination's 1-byte identifier.
    const uint8_t wide[] = {0x81, 1};
    const opentlv_element_t late{{wide, 2}, {}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, nullptr, nullptr, &late, nullptr));
    format fixed;
    ASSERT_EQ(result::ok, fixed.init({{1}, {1, byte_order::big_endian}}));
    opentlv_document_measure_frame_t sum{};
    opentlv_write_frame_t writer{};
    size_t saved{};
    opentlv_document_workspace_t work{&sum, 1, &saved, 1, &writer, 1};
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_encode_format(tree, nullptr, &fixed.native(), &work, output,
                                             sizeof output, &written));
    EXPECT_EQ(99u, written);
    EXPECT_TRUE(
        std::all_of(std::begin(output), std::end(output), [](uint8_t b) { return b == 0xcc; }));
}

TEST_F(DocumentFormat, ComparesFixedConfigurationsByValueForSelectedSubtrees)
{
    size_t calls = 0;
    options.classifier = {document_test::count_classify, &calls};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init_fixed(&options.format, &document_test::one_byte));
    const uint8_t bytes[] = {1, 1, 0xab, 2, 0};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, bytes, sizeof bytes, nullptr, 0, &tree));
    format dest;
    size_t size = 0;
    const auto node = first();
    for (auto order : {byte_order::little_endian, byte_order::big_endian}) {
        for (uint8_t width : {uint8_t{1}, uint8_t{2}}) {
            ASSERT_EQ(result::ok, dest.init({{1}, {width, order}}));
            ASSERT_EQ(OPENTLV_OK,
                      opentlv_document_measure_format(tree, node, &dest.native(), nullptr, &size));
            EXPECT_EQ(2u + width, size);
        }
    }
    ASSERT_EQ(result::ok, dest.init({{2}, {1, byte_order::big_endian}}));
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_measure_format(tree, node, &dest.native(), nullptr, &size));
    EXPECT_EQ(2u, calls);
}

TEST_F(DocumentFormat, PlansForDifferentCapabilitiesOnTheSameCallbackTable)
{
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    opentlv_format_t destination{};
    ASSERT_EQ(OPENTLV_OK, opentlv_format_init(
                              &destination,
                              options.format.capabilities &
                                  ~static_cast<unsigned>(OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ),
                              options.format.ops, options.format.context));
    opentlv_document_requirements_t need{};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_requirements(tree, nullptr, &destination, &need));
    EXPECT_EQ(2u, need.measure_frames);
    EXPECT_EQ(2u, need.constructed_sizes);
    EXPECT_EQ(2u, need.write_frames);
    opentlv_document_measure_frame_t sums[2]{};
    const opentlv_document_workspace_t work{sums, 2, nullptr, 0, nullptr, 0};
    size_t size = 0;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_measure_format(tree, nullptr, &destination, &work, &size));
    EXPECT_EQ(13u, size);
}

TEST_F(DocumentFormat, RefusesAnOverflowingParentBeforePublishingAnInsertedChild)
{
    struct padded_profile : profile {
        result measure(tag_view tag, logical_size value, std::optional<kind> role,
                       measurement &out) const noexcept
        {
            out = {tag.size, value, role == kind::primitive ? SIZE_MAX / 2 : 0};
            return result::ok;
        }
    } padding;
    format descriptor;
    constexpr auto readable = format_capability::decode | format_capability::classify |
                              format_capability::measure | format_capability::structural_read;
    ASSERT_EQ(result::ok, descriptor.init<readable>(padding));
    options.format = descriptor.native();
    options.max_size = SIZE_MAX;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    const opentlv_element_t container{{wire, 1}, {}};
    const uint8_t bytes[] = {2, 0, 0xee};
    const opentlv_element_t leaf{{bytes, 1}, {}};
    const opentlv_document_node_t *root = nullptr, *child = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, nullptr, nullptr, &container, &root));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, root, nullptr, &leaf, &child));
    const auto *out = root;
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_document_insert(tree, root, nullptr, &leaf, &out));
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW,
              opentlv_document_insert_subtree_format(tree, root, nullptr, bytes, sizeof bytes,
                                                     nullptr, 0, &out));
    EXPECT_EQ(root, out);
    EXPECT_EQ(child, first(root));
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(2u, revision);
}

TEST_F(DocumentFormat, RejectsAnOverflowingDestinationSequenceBeforePublishingSize)
{
    struct padded_format {
        result validate() const noexcept { return result::ok; }
        result measure(tag_view tag, logical_size value, std::optional<kind>,
                       measurement &out) const noexcept
        {
            out = {tag.size, value, SIZE_MAX / 2};
            return result::ok;
        }
    } padding;
    format padded;
    ASSERT_EQ(result::ok, padded.init<format_capability::measure>(padding));
    const uint8_t roots[] = {1, 0, 0xee, 2, 0, 0xee};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, roots, sizeof roots, nullptr, 0, &tree));
    size_t size = 99;
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW,
              opentlv_document_measure_format(tree, nullptr, &padded.native(), nullptr, &size));
    EXPECT_EQ(99u, size);
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_measure_format(tree, first(), &padded.native(), nullptr, &size));
    EXPECT_EQ(SIZE_MAX / 2 + 1, size);
}

TEST_F(DocumentFormat, ImportsBelowAnExistingParentAndRejectsLegacyFixedWorkspace)
{
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    const opentlv_element_t empty{{wire, 1}, {}};
    const opentlv_document_node_t *root = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, nullptr, nullptr, &empty, &root));
    const uint8_t primitive[] = {2, 0, 0xee};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_insert_subtree_format(tree, root, nullptr, primitive,
                                                     sizeof primitive, nullptr, 0, nullptr));
    location(first(root), 0, sizeof primitive);
    size_t size = 99;
    EXPECT_EQ(OPENTLV_ERR_UNSUPPORTED,
              opentlv_document_measure(tree, nullptr, &document_test::one_byte, &size));
    EXPECT_EQ(99u, size);
    EXPECT_EQ(OPENTLV_ERR_UNSUPPORTED, opentlv_document_insert_constructed(
                                           tree, root, nullptr, &empty, nullptr, 0, nullptr));
    EXPECT_EQ(OPENTLV_ERR_UNSUPPORTED,
              opentlv_document_insert_subtree(tree, root, nullptr, primitive, sizeof primitive,
                                              nullptr, 0, nullptr));
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_document_insert_subtree_format(tree, root, nullptr, wire,
                                                                        12, frames, 2, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_measure_format(tree, nullptr, nullptr, nullptr, &size));
    EXPECT_EQ(6u, size);
}

TEST_F(DocumentFormat, ValidatesCreationAndReaderArgumentsBeforePublication)
{
    auto invalid = options;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create_format(nullptr, &tree));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create_format(&options, nullptr));
    invalid.format = {};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_create_format(&invalid, &tree));
    format decode_only;
    ASSERT_EQ(result::ok, decode_only.init<format_capability::decode>(policy));
    invalid.format = decode_only.native();
    EXPECT_EQ(OPENTLV_ERR_UNSUPPORTED, opentlv_document_create_format(&invalid, &tree));
    format measured;
    ASSERT_EQ(result::ok, measured.init<format_capability::measure>(policy));
    invalid.format = measured.native();
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create_format(&invalid, &tree));
    invalid = options;
    auto bad_allocator = allocator;
    invalid.allocator = &bad_allocator;
    bad_allocator.allocate = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create_format(&invalid, &tree));
    bad_allocator = allocator;
    bad_allocator.release = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_create_format(&invalid, &tree));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_parse_format(&options, nullptr, 1, nullptr, 0, &tree));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_parse_format(&options, nullptr, 0, nullptr, 1, &tree));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_parse_format(&options, nullptr, 0, nullptr, 0, nullptr));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_create_format(&options, nullptr));
    opentlv_document_builder_t *builder = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_builder_create_format(nullptr, &builder));
    heap.fail_at = heap.requests + 1;
    EXPECT_EQ(OPENTLV_ERR_ALLOCATION, opentlv_document_builder_create_format(&options, &builder));
    EXPECT_EQ(nullptr, builder);
    EXPECT_EQ(nullptr, tree);
}

TEST_F(DocumentFormat, RejectsInvalidImportsAndForeignHandlesWithoutChangingOutputs)
{
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    opentlv_document_t *other = nullptr;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &other));
    const opentlv_document_node_t *foreign = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_first_child(other, nullptr, &foreign));
    const opentlv_element_t container{{wire, 1}, {wire + 5, 5}};
    const opentlv_document_node_t *out = foreign;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_insert_subtree_format(
                                           tree, foreign, nullptr, wire, 12, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_insert_subtree_format(
                                           tree, nullptr, nullptr, nullptr, 0, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert_subtree_format(
                                        nullptr, nullptr, nullptr, wire, 12, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert_constructed_format(
                                        nullptr, nullptr, nullptr, &container, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert_constructed_format(
                                        tree, nullptr, nullptr, nullptr, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace_constructed_format(
                                        nullptr, foreign, &container, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_replace_constructed_format(
                                        tree, nullptr, &container, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_replace_constructed_format(tree, foreign, nullptr, frames, 2, &out));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_replace_constructed_format(
                                           tree, foreign, &container, frames, 2, &out));
    auto bad = container;
    bad.value.data = nullptr;
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert_constructed_format(
                                        tree, nullptr, nullptr, &bad, frames, 2, &out));
    bad = container;
    bad.tag = {wire + 5, 2};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_insert_constructed_format(
                                           tree, nullptr, nullptr, &bad, frames, 2, &out));
    bad.tag.size = 1;
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE, opentlv_document_insert_constructed_format(
                                                tree, nullptr, nullptr, &bad, frames, 2, &out));
    EXPECT_EQ(foreign, out);
    size_t size = 99;
    opentlv_document_requirements_t need{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_requirements(nullptr, nullptr, nullptr, &need));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_requirements(tree, foreign, nullptr, &need));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_requirements(tree, nullptr, nullptr, nullptr));
    const opentlv_format_t uninitialized{};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_measure_format(tree, nullptr, &uninitialized, nullptr, &size));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_measure_format(tree, nullptr, nullptr, nullptr, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_measure_format(tree, foreign, nullptr, nullptr, &size));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_encode_format(tree, nullptr, nullptr, nullptr, nullptr, 1, &size));
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
              opentlv_document_encode_format(tree, nullptr, nullptr, nullptr, nullptr, 0, nullptr));
    opentlv_document_workspace_t work{};
    for (size_t *capacity : {&work.measure_capacity, &work.size_capacity, &work.write_capacity}) {
        *capacity = 1;
        EXPECT_EQ(OPENTLV_ERR_NULL_ARG,
                  opentlv_document_encode_format(tree, nullptr, nullptr, &work, nullptr, 0, &size));
        *capacity = 0;
    }
    EXPECT_EQ(99u, size);
    EXPECT_EQ(OPENTLV_OK,
              opentlv_document_encode_format(tree, nullptr, nullptr, nullptr, nullptr, 0, &size));
    EXPECT_EQ(0u, size);
    opentlv_document_source_span_t span{};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_source_span(tree, foreign, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_source_span(tree, foreign, &span));
    opentlv_document_destroy(other);
}

TEST_F(DocumentFormat, RejectsConflictingSemanticClassificationBeforeAllocation)
{
    size_t calls = 0;
    options.classifier = {document_test::count_classify, &calls};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    const opentlv_element_t root{{wire, 1}, {}};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert(tree, nullptr, nullptr, &root, nullptr));
    opentlv_element_t bad = root;
    bad.tag = {nullptr, 1};
    EXPECT_EQ(OPENTLV_ERR_NULL_ARG, opentlv_document_insert(tree, nullptr, nullptr, &bad, nullptr));
    bad.tag = {nullptr, 0};
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_insert(tree, nullptr, nullptr, &bad, nullptr));
    bad.tag = {wire + 5, 1};
    EXPECT_EQ(OPENTLV_ERR_INVALID_TAG_SIZE,
              opentlv_document_insert(tree, nullptr, nullptr, &bad, nullptr));
    EXPECT_EQ(1u, heap.requests);
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(0u, revision);
    const opentlv_element_t agreed{{wire + 12, 1}, {}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert(tree, nullptr, nullptr, &agreed, nullptr));
}

TEST_F(DocumentFormat, ParseReleasesEveryPartialTreeAndPreservesAnExistingOutput)
{
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    auto previous = tree;
    for (size_t step = 0; step < 5; ++step) {
        heap.fail_at = heap.requests + step;
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION,
                  opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
        EXPECT_EQ(previous, tree);
        EXPECT_EQ(1u, heap.live.size());
    }
    options.max_depth = 1;
    EXPECT_EQ(OPENTLV_ERR_DEPTH,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    options.max_depth = 2;
    options.max_nodes = 3;
    EXPECT_EQ(OPENTLV_ERR_LIMIT,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    options.max_nodes = 4;
    options.max_size = 12;
    EXPECT_EQ(OPENTLV_ERR_LIMIT,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    EXPECT_EQ(previous, tree);
    EXPECT_EQ(1u, heap.live.size());
}

TEST_F(DocumentFormat, ShortMeasureStackPrecedesAnEarlierDestinationTagError)
{
    // A wide primitive is followed by an empty container. Fixed accepts one-byte tags.
    const uint8_t input[] = {0x81, 1, 0, 0xee, 0x20, 0, 0xee};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, input, sizeof input, frames, 2, &tree));
    format fixed;
    ASSERT_EQ(result::ok, fixed.init({{1}, {1, byte_order::big_endian}}));
    opentlv_document_measure_frame_t sum{};
    opentlv_write_frame_t writer{};
    size_t saved = 0, size = 99;
    opentlv_document_workspace_t work{&sum, 0, &saved, 1, &writer, 1};
    std::array<uint8_t, 8> output{};
    output.fill(0xcc);
    const auto sentinel = output;
    for (const auto expected : {OPENTLV_ERR_DEPTH, OPENTLV_ERR_INVALID_TAG_SIZE}) {
        EXPECT_EQ(expected,
                  opentlv_document_measure_format(tree, nullptr, &fixed.native(), &work, &size));
        EXPECT_EQ(99u, size);
        EXPECT_EQ(expected, opentlv_document_encode_format(tree, nullptr, &fixed.native(), &work,
                                                           output.data(), output.size(), &size));
        EXPECT_EQ(99u, size);
        EXPECT_EQ(sentinel, output);
        work.measure_capacity = 1;
    }
}

TEST_F(DocumentFormat, ChecksEveryWorkspaceArrayAndPreservesShortOutput)
{
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    profile wider{1};
    format dest;
    ASSERT_EQ(result::ok, dest.init<capabilities>(wider));
    opentlv_document_measure_frame_t sums[2]{};
    opentlv_write_frame_t writers[2]{};
    size_t saved[2]{};
    opentlv_document_workspace_t work{sums, 2, saved, 2, writers, 2};
    std::array<uint8_t, 15> output{};
    output.fill(0xcc);
    const auto sentinel = output;
    size_t size = 99;
    --work.measure_capacity;
    EXPECT_EQ(OPENTLV_ERR_DEPTH,
              opentlv_document_measure_format(tree, nullptr, &dest.native(), &work, &size));
    EXPECT_EQ(99u, size);
    for (size_t *capacity : {&work.measure_capacity, &work.size_capacity, &work.write_capacity}) {
        *capacity = 1;
        EXPECT_EQ(OPENTLV_ERR_DEPTH,
                  opentlv_document_encode_format(tree, nullptr, &dest.native(), &work,
                                                 output.data(), output.size(), &size));
        EXPECT_EQ(99u, size);
        EXPECT_EQ(sentinel, output);
        *capacity = SIZE_MAX;
        EXPECT_EQ(OPENTLV_ERR_OVERFLOW,
                  opentlv_document_encode_format(tree, nullptr, &dest.native(), &work,
                                                 output.data(), output.size(), &size));
        EXPECT_EQ(99u, size);
        EXPECT_EQ(sentinel, output);
        *capacity = 2;
    }
    EXPECT_EQ(OPENTLV_ERR_BUFFER_TOO_SHORT,
              opentlv_document_encode_format(tree, nullptr, &dest.native(), &work, output.data(),
                                             output.size() - 1, &size));
    EXPECT_EQ(output.size(), size);
    EXPECT_EQ(sentinel, output);
}

TEST_F(DocumentFormat, StagesSubtreeImportsAcrossEveryAllocationFailure)
{
    ASSERT_EQ(OPENTLV_OK, opentlv_document_create_format(&options, &tree));
    const opentlv_document_node_t *node = nullptr;
    for (size_t i = 0; i < 3; ++i) {
        heap.fail_at = heap.requests + i;
        EXPECT_EQ(OPENTLV_ERR_ALLOCATION, opentlv_document_insert_subtree_format(
                                              tree, nullptr, nullptr, wire, 12, frames, 2, &node));
        EXPECT_EQ(nullptr, node);
        EXPECT_EQ(nullptr, first());
        EXPECT_EQ(1u, heap.live.size());
    }
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_insert_subtree_format(tree, nullptr, nullptr, wire, sizeof wire,
                                                     frames, 2, &node));
    EXPECT_EQ(OPENTLV_ERR_DEPTH, opentlv_document_insert_subtree_format(
                                     tree, nullptr, nullptr, wire, 12, frames, 1, &node));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_subtree_format(tree, nullptr, nullptr, wire, 12,
                                                                 frames, 2, &node));
    location(first(node), 3, 8);
    const opentlv_element_t semantic{{wire, 1}, {wire + 5, 5}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_replace_constructed_format(tree, node, &semantic,
                                                                      nullptr, 0, &node));
    location(node, 0, 0);
    location(first(node), 0, 5);
    const opentlv_document_node_t *inserted = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_insert_constructed_format(tree, nullptr, node, &semantic,
                                                                     nullptr, 0, &inserted));
    EXPECT_EQ(inserted, first());
    location(first(inserted), 0, 5);
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(3u, revision);
}

TEST_F(DocumentFormat, RetriesClosingAnIncompleteContainerAndRejectsAnUnrepresentableErase)
{
    profile nonempty{8, false, nullptr, true};
    format constrained;
    ASSERT_EQ(result::ok, constrained.init<capabilities>(nonempty));
    options.format = constrained.native();
    opentlv_document_builder_t *builder = nullptr;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create_format(&options, &builder));
    const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{wire, 1}, {}}};
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    const opentlv_event_t leaf{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{wire + 5, 2}, {}}};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &begin, nullptr));
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH,
              opentlv_document_builder_add_source(builder, &end, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &leaf, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &end, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &tree));
    opentlv_document_builder_destroy(builder);
    const auto root = first(), child = first(root);
    EXPECT_EQ(OPENTLV_ERR_INVALID_LENGTH, opentlv_document_erase(tree, child));
    EXPECT_EQ(child, first(root));
    uint64_t revision;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_revision(tree, &revision));
    EXPECT_EQ(0u, revision);
    opentlv_document_destroy(tree);
    tree = nullptr;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_document_parse_format(&options, wire, sizeof wire, frames, 2, &tree));
    opentlv_document_destroy(tree);
    tree = nullptr;
}

TEST_F(DocumentFormat, BuilderChecksSourceAndKindBeforePublishingAnEvent)
{
    opentlv_document_builder_t *builder = nullptr;
    options.max_nodes = 2;
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_create_format(&options, &builder));
    const opentlv_event_t begin{OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{wire, 1}, {nullptr, 0}}};
    const opentlv_event_t leaf{OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{wire + 5, 2}, {nullptr, 0}}};
    const opentlv_event_t end{OPENTLV_EVENT_KIND_END, 0, 0, {}};
    opentlv_document_source_location_t span{SIZE_MAX, 3};
    EXPECT_EQ(OPENTLV_ERR_OVERFLOW, opentlv_document_builder_add_source(builder, &begin, &span));
    span = {0, 0};
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_add_source(builder, &begin, &span));
    span = {10, 12};
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &begin, &span));
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG, opentlv_document_builder_finish(builder, &tree));
    auto conflict = leaf;
    conflict.kind = OPENTLV_EVENT_KIND_BEGIN;
    EXPECT_EQ(OPENTLV_ERR_INVALID_ARG,
              opentlv_document_builder_add_source(builder, &conflict, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &leaf, nullptr));
    EXPECT_EQ(OPENTLV_ERR_LIMIT, opentlv_document_builder_add_source(builder, &leaf, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_add_source(builder, &end, nullptr));
    ASSERT_EQ(OPENTLV_OK, opentlv_document_builder_finish(builder, &tree));
    opentlv_document_builder_destroy(builder);
    location(first(), 10, 12);
    location(first(first()), 0, 0);
}
} // namespace
