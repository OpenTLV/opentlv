// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "internal/import.h"
#include "opentlv/io/format_io.h"

static opentlv_result_t read_roots(import_state_t *state, const uint8_t *data, size_t size,
                                   opentlv_read_frame_t *frames, size_t capacity, int single)
{
    opentlv_format_tree_reader_t reader;
    const opentlv_classifier_t *policy = &state->tree->classifier;
    opentlv_result_t result =
        opentlv_format_tree_reader_init(&reader, data, size, &state->tree->home,
                                        policy->classify ? policy : NULL, frames, capacity);
    opentlv_event_t event;
    while (result == OPENTLV_OK) {
        result = opentlv_format_tree_reader_next(&reader, &event, NULL);
        if (result == OPENTLV_END) {
            return single && !state->tree->first ? OPENTLV_ERR_INVALID_ARG : OPENTLV_OK;
        }
        if (result != OPENTLV_OK) {
            break;
        }
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            result = close_import(state);
            continue;
        }
        const int begin = event.kind == OPENTLV_EVENT_KIND_BEGIN;
        const size_t end = begin ? frames[reader.depth - 1].end : reader.input.pos;
        if (single && event.depth == 0 && end != size) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        const opentlv_document_source_location_t source = {event.offset, end - event.offset};
        result = add_node(state, &event.element,
                          begin ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE, &source);
    }
    return result;
}

opentlv_result_t opentlv_document_parse_format(const opentlv_document_format_options_t *options,
                                               const uint8_t *data, size_t size,
                                               opentlv_read_frame_t *frames, size_t capacity,
                                               opentlv_document_t **document)
{
    if (!document || (!data && size) || (!frames && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_t *created;
    opentlv_result_t result = opentlv_document_create_format(options, &created);
    if (result != OPENTLV_OK) {
        return result;
    }
    import_state_t state = {created, created, NULL, 0};
    result = read_roots(&state, data, size, frames, capacity, 0);
    if (result != OPENTLV_OK) {
        opentlv_document_destroy(created);
        return result;
    }
    *document = created;
    return OPENTLV_OK;
}

/* For a semantic constructed root, read only its supplied child sequence.
 * For a wire subtree, require one complete framed root. */
static opentlv_result_t import_edit(opentlv_document_t *document, opentlv_document_node_t *parent,
                                    opentlv_document_node_t *before,
                                    opentlv_document_node_t *target,
                                    const opentlv_element_t *container, const uint8_t *data,
                                    size_t size, opentlv_read_frame_t *frames, size_t capacity,
                                    const opentlv_document_node_t **out)
{
    if (opentlv_document_invalid_position(document, parent, before)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_document_t staged = *document;
    import_state_t state = {document, &staged, NULL, 0};
    staged.first = NULL;
    staged.last = NULL;
    staged.size = 0;
    staged.nodes = 0;
    const size_t retained = document->nodes - (target ? opentlv_document_subtree_nodes(target) : 0);
    staged.max_nodes -= retained;
    for (const opentlv_document_node_t *p = parent; p; p = p->parent) {
        --staged.max_depth;
    }

    opentlv_result_t result = OPENTLV_OK;
    if (container) {
        result = opentlv_value_validate(&container->value);
        if (result != OPENTLV_OK) {
            return result;
        }
        result = opentlv_size_to_native(container->value.size, &size);
        if (result != OPENTLV_OK) {
            return result;
        }
        data = container->value.data;
        opentlv_kind_t kind;
        result = opentlv_document_classify(document, &container->tag, &kind);
        if (result != OPENTLV_OK || kind != OPENTLV_KIND_CONSTRUCTED) {
            return result == OPENTLV_OK ? OPENTLV_ERR_INVALID_ARG : result;
        }
        if (document->header_size && container->tag.size != document->home.fixed.identifier.size) {
            return OPENTLV_ERR_INVALID_TAG_SIZE;
        }
        const opentlv_document_source_location_t none = {0, 0};
        result = add_node(&state, container, kind, &none);
    }
    if (result == OPENTLV_OK) {
        result = read_roots(&state, data, size, frames, capacity, !container);
    }
    if (result == OPENTLV_OK && container) {
        result = close_import(&state);
    }
    const size_t removed = target ? opentlv_document_node_encoded_size(target) : 0;
    if (result == OPENTLV_OK) {
        result = opentlv_document_resize(document, parent, staged.size, removed, 0);
    }
    if (result != OPENTLV_OK) {
        if (staged.first) {
            opentlv_document_release_subtree(document, staged.first);
        }
        return result;
    }
    (void)opentlv_document_resize(document, parent, staged.size, removed, 1);
    if (target) {
        opentlv_document_node_replace(document, target, staged.first, staged.nodes);
    } else {
        opentlv_document_node_link(document, parent, before, staged.first, staged.nodes);
    }
    ++document->revision;
    if (out) {
        *out = staged.first;
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_insert_subtree_format(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const uint8_t *data, size_t size,
    opentlv_read_frame_t *frames, size_t capacity, const opentlv_document_node_t **node)
{
    if (!document) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return import_edit(document, (opentlv_document_node_t *)parent,
                       (opentlv_document_node_t *)before, NULL, NULL, data, size, frames, capacity,
                       node);
}

opentlv_result_t opentlv_document_insert_constructed_format(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const opentlv_element_t *element,
    opentlv_read_frame_t *frames, size_t capacity, const opentlv_document_node_t **node)
{
    if (!document || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return import_edit(document, (opentlv_document_node_t *)parent,
                       (opentlv_document_node_t *)before, NULL, element, NULL, 0, frames, capacity,
                       node);
}

opentlv_result_t opentlv_document_replace_constructed_format(
    opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_element_t *element, opentlv_read_frame_t *frames, size_t capacity,
    const opentlv_document_node_t **replacement)
{
    if (!document || !node || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return import_edit(document, node->parent, NULL, (opentlv_document_node_t *)node, element, NULL,
                       0, frames, capacity, replacement);
}
