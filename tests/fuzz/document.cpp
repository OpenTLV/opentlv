#include "../integration/import_model.hpp"
#include "check.h"

#include <opentlv/document/document.hpp>

#include <algorithm>
#include <cstdlib>

namespace {

using document_model::bytes;
using opentlv::result;

constexpr size_t max_frames = 8;
constexpr opentlv_fixed_format_t format{{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};

struct budget {
    size_t live = 0;
    bool refuse = false;
};

void *allocate(void *context, size_t size)
{
    auto &heap = *static_cast<budget *>(context);
    if (heap.refuse) {
        return nullptr;
    }
    CHECK(size > 0 && size <= 32768 - heap.live);
    void *block = std::malloc(size);
    CHECK(block);
    heap.live += size;
    return block;
}

void release(void *context, void *block, size_t size)
{
    auto &heap = *static_cast<budget *>(context);
    CHECK(block && size > 0 && size <= heap.live);
    heap.live -= size;
    std::free(block);
}

void check_encoding(const opentlv::document &doc, opentlv::document_node node,
                    const bytes &expected)
{
    const auto destination = opentlv::from_c(format);
    size_t size = SIZE_MAX;
    CHECK(doc.measure(node, destination, size) == result::ok && size == expected.size());
    opentlv::frame frames[max_frames];
    bytes output(size + 1, 0xA5);
    size_t written = SIZE_MAX;
    if (size) {
        const auto guard = output;
        CHECK(doc.encode(node, destination, {output.data(), size - 1}, {frames, max_frames},
                         written) == result::buffer_too_short);
        CHECK(written == size && output == guard);
        if (node && (expected.front() & 0xF0) == 0x20) {
            written = SIZE_MAX;
            CHECK(doc.encode(node, destination, {output.data(), size}, {}, written) ==
                  result::depth);
            CHECK(written == SIZE_MAX && output == guard);
        }
    }
    CHECK(doc.encode(node, destination, {output.data(), size}, {frames, max_frames}, written) ==
          result::ok);
    CHECK(written == size && output.back() == 0xA5);
    CHECK(std::equal(expected.begin(), expected.end(), output.begin()));
}

// Remove the first root and reimport it in its original position. Its next
// sibling (possibly null) survives both edits. Reacquire the imported root.
void check_edits(opentlv::document &doc, const bytes &wire, size_t root_size)
{
    opentlv::document_node root, next;
    CHECK(doc.first_child({}, root) == result::ok && root);
    CHECK(doc.next_sibling(root, next) == result::ok);
    const bytes selected(wire.begin(), wire.begin() + root_size);
    opentlv::frame frames[max_frames];
    const opentlv::frame_workspace workspace{frames, max_frames};
    opentlv::document_node imported = root;
    // A one-byte prefix cannot contain the tag and length of a root.
    CHECK(doc.insert_subtree({}, next, {selected.data(), 1}, workspace, &imported) ==
          result::truncated);
    uint64_t revision = UINT64_MAX;
    CHECK(imported == root && doc.revision(revision) == result::ok && revision == 0);
    check_encoding(doc, root, selected);
    check_encoding(doc, {}, wire);

    CHECK(doc.erase(root) == result::ok);
    check_encoding(doc, {}, bytes(wire.begin() + root_size, wire.end()));
    imported = {};
    CHECK(doc.insert_subtree({}, next, {selected.data(), selected.size()}, workspace, &imported) ==
          result::ok);
    CHECK(imported && doc.revision(revision) == result::ok && revision == 2);
    check_encoding(doc, imported, selected);
    check_encoding(doc, {}, wire);
}

void check_builder(const opentlv_document_options_t &options, const bytes &wire,
                   const std::vector<opentlv_event_t> &events, uint8_t control, budget &heap)
{
    opentlv_document_builder_t *builder = nullptr;
    CHECK(opentlv_document_builder_create(&options, &builder) == OPENTLV_OK);
    opentlv_document_t *published = nullptr;
    for (size_t i = 0; i < events.size(); ++i) {
        const auto &event = events[i];
        if ((control & 0x80) && i == (control & 0x3F) % events.size()) {
            opentlv_document_builder_destroy(builder);
            return;
        }
        if (event.kind != OPENTLV_EVENT_KIND_END) {
            const size_t before = heap.live;
            heap.refuse = true;
            CHECK(opentlv_document_builder_add(builder, &event) == OPENTLV_ERR_ALLOCATION);
            heap.refuse = false;
            CHECK(heap.live == before);
        }
        CHECK(opentlv_document_builder_add(builder, &event) == OPENTLV_OK);
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            CHECK(opentlv_document_builder_finish(builder, &published) == OPENTLV_ERR_INVALID_ARG);
            CHECK(!published);
        }
    }
    CHECK(opentlv_document_builder_finish(builder, &published) == OPENTLV_OK && published);
    opentlv_document_t *second = nullptr;
    CHECK(opentlv_document_builder_finish(builder, &second) == OPENTLV_ERR_INVALID_ARG && !second);
    opentlv_document_builder_destroy(builder);

    opentlv_frame_t frames[max_frames];
    bytes output(wire.size());
    size_t written = SIZE_MAX;
    CHECK(opentlv_document_encode(published, nullptr, &format, output.data(), output.size(), frames,
                                  max_frames, &written) == OPENTLV_OK);
    CHECK(written == wire.size() && output == wire);
    opentlv_document_destroy(published);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 5 || size > 1024) {
        return 0;
    }
    budget heap;
    size_t calls = 0;
    const opentlv_allocator_t allocator{allocate, release, &heap};
    const size_t capacity = data[0] % (max_frames + 1);
    const opentlv_document_options_t options{format,
                                             {document_model::classify, &calls},
                                             &allocator,
                                             data[1] % (max_frames + 1),
                                             data[2] % 33u,
                                             data[3],
                                             static_cast<uint32_t>((data[4] >> 6) & 1)};
    const bytes wire(data + 5, data + size);
    const auto model = import_model::parse(wire, format, options.classifier, capacity,
                                           options.max_depth, options.max_nodes, options.max_size);
    {
        opentlv::frame frames[max_frames];
        opentlv::document doc;
        const auto status =
            opentlv::document::parse(options, {wire.data(), wire.size()}, {frames, capacity}, doc);
        CHECK(opentlv::to_c(status) == model.result);
        if (status != result::ok) {
            CHECK(!doc && heap.live == 0);
            return 0;
        }
        check_encoding(doc, {}, wire);
        const auto &tree = model.built.tree();
        const auto &roots = tree.children(document_model::none);
        if (!roots.empty()) {
            check_edits(doc, wire, static_cast<size_t>(tree.encoded_size(roots.front())));
        }
    }
    CHECK(heap.live == 0);
    const auto trace = structure_model::read(wire, format, options.classifier, capacity);
    CHECK(trace.result == OPENTLV_END);
    check_builder(options, wire, trace.events, data[4], heap);
    CHECK(heap.live == 0);
    return 0;
}
