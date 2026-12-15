// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_INTERNAL_IMPORT_H
#define OPENTLV_DOCUMENT_INTERNAL_IMPORT_H

#include "storage.h"

/* In an unfinished sequence, only complete children contribute to their
 * parent's accumulated value. At END that value is measured once, so even
 * formats that reject an empty or partially filled container can be built.
 * The owner and the detached working tree may be different records.
 */
typedef struct import_state {
    opentlv_document_t *owner;
    opentlv_document_t *tree;
    opentlv_document_node_t *open;
    size_t depth;
} import_state_t;

static inline opentlv_result_t add_node(import_state_t *state, const opentlv_element_t *element,
                                        opentlv_kind_t kind,
                                        const opentlv_document_source_location_t *source)
{
    if (kind == OPENTLV_KIND_CONSTRUCTED && state->depth >= state->tree->max_depth) {
        return OPENTLV_ERR_DEPTH;
    }
    if (state->tree->nodes >= state->tree->max_nodes) {
        return OPENTLV_ERR_LIMIT;
    }
    /* An open node reserves its identifier, which every valid prefix contains.
     * Each finished child charges its complete extent to the document once. */
    size_t extent = element->tag.size;
    if (kind == OPENTLV_KIND_PRIMITIVE) {
        const opentlv_result_t result = opentlv_document_extent(&state->tree->home, &element->tag,
                                                                element->value.size, kind, &extent);
        if (result != OPENTLV_OK) {
            return result;
        }
    }
    if (extent > state->tree->max_size - state->tree->size) {
        return OPENTLV_ERR_LIMIT;
    }
    opentlv_document_node_t *node;
    const opentlv_result_t result =
        opentlv_document_node_create(state->owner, element, kind, extent, source, &node);
    if (result != OPENTLV_OK) {
        return result;
    }
    opentlv_document_node_append(state->tree, state->open, node, 1);
    state->tree->size += extent;
    if (kind == OPENTLV_KIND_CONSTRUCTED) {
        state->open = node;
        ++state->depth;
    } else if (state->open) {
        state->open->value_size += extent;
    }
    return OPENTLV_OK;
}

static inline opentlv_result_t close_import(import_state_t *state)
{
    opentlv_document_node_t *node = state->open;
    if (!node) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_tag_t tag = {opentlv_document_node_bytes(node), node->tag_size};
    size_t extent;
    const opentlv_result_t result =
        opentlv_document_extent(&state->tree->home, &tag, node->value_size, node->kind, &extent);
    if (result != OPENTLV_OK) {
        return result;
    }
    const size_t framing = extent - node->value_size;
    const size_t extra = framing - node->tag_size;
    if (extra > state->tree->max_size - state->tree->size) {
        return OPENTLV_ERR_LIMIT;
    }
    state->tree->size += extra;
    node->framing_size = framing;
    if (node->parent) {
        node->parent->value_size += extent;
    }
    state->open = node->parent;
    --state->depth;
    return OPENTLV_OK;
}

#endif /* OPENTLV_DOCUMENT_INTERNAL_IMPORT_H */
