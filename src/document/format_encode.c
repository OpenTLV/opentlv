// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "internal/storage.h"
#include "opentlv/document/encode.h"
#include "opentlv/io/format_io.h"

/* A selection ends after the requested subtree, or after the last root. */
typedef struct traversal {
    const opentlv_document_node_t *node;
    const opentlv_document_node_t *selected;
    size_t depth;
    int closing;
} traversal_t;

static traversal_t start(const opentlv_document_t *document, const opentlv_document_node_t *node)
{
    const traversal_t walk = {node ? node : document->first, node, 0, 0};
    return walk;
}

static void advance(traversal_t *walk)
{
    const opentlv_document_node_t *node = walk->node;
    if (!walk->closing && node->kind == OPENTLV_KIND_CONSTRUCTED) {
        if (node->first_child) {
            walk->node = node->first_child;
            ++walk->depth;
        } else {
            walk->closing = 1;
        }
    } else if (node == walk->selected) {
        walk->node = NULL;
    } else if (node->next) {
        walk->node = node->next;
        walk->closing = 0;
    } else {
        walk->node = node->parent;
        if (walk->node) {
            --walk->depth;
            walk->closing = 1;
        }
    }
}

static int is_home(const opentlv_format_t *home, const opentlv_format_t *dest)
{
    if (!dest) {
        return 1;
    }
    if (dest->ops != home->ops || dest->capabilities != home->capabilities) {
        return 0;
    }
    if (home->capabilities & OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN) {
        return home->fixed.identifier.size == dest->fixed.identifier.size &&
               home->fixed.length.size == dest->fixed.length.size &&
               home->fixed.length.byte_order == dest->fixed.length.byte_order;
    }
    if (home->stream) {
        return home->limits.max_depth == dest->limits.max_depth &&
               home->limits.max_tag_octets == dest->limits.max_tag_octets &&
               home->limits.max_value_octets == dest->limits.max_value_octets;
    }
    return home->context == dest->context;
}

static opentlv_result_t selection(const opentlv_document_t *document,
                                  const opentlv_document_node_t *node, const opentlv_format_t *dest,
                                  unsigned capability)
{
    if (!document) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_format_t *format = dest ? dest : &document->home;
    if (!format->ops) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return format->capabilities & capability ? OPENTLV_OK : OPENTLV_ERR_UNSUPPORTED;
}

static opentlv_result_t checked_counts(opentlv_document_requirements_t counts,
                                       opentlv_document_requirements_t *out)
{
    if (counts.write_frames > SIZE_MAX / sizeof(opentlv_write_frame_t) ||
        counts.measure_frames > SIZE_MAX / sizeof(opentlv_document_measure_frame_t) ||
        counts.constructed_sizes > SIZE_MAX / sizeof(size_t)) {
        return OPENTLV_ERR_OVERFLOW;
    }
    *out = counts;
    return OPENTLV_OK;
}

static opentlv_document_requirements_t
count_selection(const opentlv_document_t *document, const opentlv_document_node_t *node, int home)
{
    opentlv_document_requirements_t counts = {0, 0, 0};
    for (traversal_t walk = start(document, node); walk.node; advance(&walk)) {
        if (walk.closing || walk.node->kind != OPENTLV_KIND_CONSTRUCTED) {
            continue;
        }
        if (walk.depth >= counts.write_frames) {
            counts.write_frames = walk.depth + 1;
        }
        if (!home) {
            ++counts.constructed_sizes;
        }
    }
    counts.measure_frames = home ? 0 : counts.write_frames;
    return counts;
}

opentlv_result_t opentlv_document_requirements(const opentlv_document_t *document,
                                               const opentlv_document_node_t *node,
                                               const opentlv_format_t *format,
                                               opentlv_document_requirements_t *requirements)
{
    if (!requirements) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t result =
        selection(document, node, format, OPENTLV_FORMAT_CAPABILITY_MEASURE);
    if (result != OPENTLV_OK) {
        return result;
    }
    return checked_counts(count_selection(document, node, is_home(&document->home, format)),
                          requirements);
}

static const opentlv_document_workspace_t empty_workspace = {NULL, 0, NULL, 0, NULL, 0};

/* Assign each BEGIN a preorder slot and fill it on END. A measure-only pass
 * needs just the stack of child totals. Each node is measured exactly once. */
static opentlv_result_t plan(const opentlv_document_t *document,
                             const opentlv_document_node_t *selected, const opentlv_format_t *dest,
                             const opentlv_document_workspace_t *work, size_t *saved, size_t *size)
{
    size_t total = 0, next = 0;
    for (traversal_t walk = start(document, selected); walk.node; advance(&walk)) {
        const opentlv_document_node_t *node = walk.node;
        size_t value = node->value_size;
        /* Preflight proves a selection with no measurement stack is flat. */
        if (work->measure_frames && node->kind == OPENTLV_KIND_CONSTRUCTED) {
            opentlv_document_measure_frame_t *frame = &work->measure_frames[walk.depth];
            if (!walk.closing) {
                frame->value = total;
                frame->plan_index = next++;
                total = 0;
                continue;
            }
            value = total;
            total = frame->value;
            if (saved) {
                saved[frame->plan_index] = value;
            }
        }
        const opentlv_tag_t tag = {opentlv_document_node_bytes(node), node->tag_size};
        size_t extent;
        const opentlv_result_t result =
            opentlv_document_extent(dest, &tag, value, node->kind, node->form, &extent);
        if (result != OPENTLV_OK) {
            return result;
        }
        if (extent > SIZE_MAX - total) {
            return OPENTLV_ERR_OVERFLOW;
        }
        total += extent;
    }
    *size = total;
    return OPENTLV_OK;
}

static opentlv_result_t prepare(const opentlv_document_t *document,
                                const opentlv_document_node_t *node, const opentlv_format_t *format,
                                const opentlv_document_workspace_t *work, int encode, size_t *size)
{
    if ((!work->measure_frames && work->measure_capacity) ||
        (encode && ((!work->constructed_sizes && work->size_capacity) ||
                    (!work->write_frames && work->write_capacity)))) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t result = selection(document, node, format,
                                              encode ? OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN
                                                     : OPENTLV_FORMAT_CAPABILITY_MEASURE);
    if (result != OPENTLV_OK) {
        return result;
    }
    const opentlv_document_requirements_t supplied = {work->measure_capacity,
                                                      encode ? work->size_capacity : 0,
                                                      encode ? work->write_capacity : 0};
    opentlv_document_requirements_t available;
    const opentlv_result_t limits = checked_counts(supplied, &available);
    if (limits != OPENTLV_OK) {
        return limits;
    }
    const int home = is_home(&document->home, format);
    if (encode || !home) {
        const opentlv_document_requirements_t counts = count_selection(document, node, home);
        const opentlv_format_t *destination = format ? format : &document->home;
        if (destination->stream && counts.write_frames > destination->limits.max_depth) {
            return OPENTLV_ERR_DEPTH;
        }
        if (available.measure_frames < counts.measure_frames ||
            (encode && (available.write_frames < counts.write_frames ||
                        available.constructed_sizes < counts.constructed_sizes))) {
            return OPENTLV_ERR_DEPTH;
        }
    }
    if (home) {
        *size = node ? opentlv_document_node_encoded_size(node) : document->size;
        return OPENTLV_OK;
    }
    return plan(document, node, format, work, encode ? work->constructed_sizes : NULL, size);
}

opentlv_result_t opentlv_document_measure_format(const opentlv_document_t *document,
                                                 const opentlv_document_node_t *node,
                                                 const opentlv_format_t *format,
                                                 const opentlv_document_workspace_t *workspace,
                                                 size_t *size)
{
    if (!size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return prepare(document, node, format, workspace ? workspace : &empty_workspace, 0, size);
}

static opentlv_result_t stored_kind(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)tag;
    *kind = *(const opentlv_kind_t *)context;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_encode_format(const opentlv_document_t *document,
                                                const opentlv_document_node_t *selected,
                                                const opentlv_format_t *format,
                                                const opentlv_document_workspace_t *workspace,
                                                uint8_t *data, size_t capacity, size_t *written)
{
    if (!written || (!data && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_document_workspace_t *work = workspace ? workspace : &empty_workspace;
    size_t size;
    opentlv_result_t result = prepare(document, selected, format, work, 1, &size);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (size > capacity) {
        *written = size;
        return OPENTLV_ERR_BUFFER_TOO_SHORT;
    }
    const int home = is_home(&document->home, format);
    opentlv_format_tree_writer_t writer;
    opentlv_kind_t role;
    const opentlv_classifier_t policy = {stored_kind, &role};
    result =
        opentlv_format_tree_writer_init(&writer, data, capacity, format ? format : &document->home,
                                        &policy, work->write_frames, work->write_capacity);
    const size_t *next_value = home ? NULL : work->constructed_sizes;
    for (traversal_t walk = start(document, selected); result == OPENTLV_OK && walk.node;
         advance(&walk)) {
        const opentlv_document_node_t *node = walk.node;
        const uint8_t *bytes = opentlv_document_node_bytes(node);
        role = node->kind;
        opentlv_event_t event = {
            OPENTLV_EVENT_KIND_END, walk.depth, 0, {{bytes, node->tag_size}, {NULL, 0}}};
        opentlv_size_t value = 0;
        if (!walk.closing) {
            if (role == OPENTLV_KIND_CONSTRUCTED) {
                event.kind = OPENTLV_EVENT_KIND_BEGIN;
                value = next_value ? *next_value++ : node->value_size;
            } else {
                event.kind = OPENTLV_EVENT_KIND_ELEMENT;
                event.element.value.data = bytes + node->tag_size;
                event.element.value.size = node->value_size;
            }
        }
        result = opentlv_format_tree_writer_write_form(
            &writer, &event, walk.closing ? NULL : &node->form,
            event.kind == OPENTLV_EVENT_KIND_BEGIN ? &value : NULL, NULL);
    }
    if (result == OPENTLV_OK) {
        *written = writer.output.pos;
    }
    return result;
}
