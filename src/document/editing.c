// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/document.h"
#include "internal/storage.h"
#include "opentlv/core/value.h"

/*
 * Insertion and replacement validate the element and every limit, then
 * allocate the new node, and only then change the tree. Nothing after the
 * allocation can fail, so a failed call leaves the document as it was.
 * Erasure also preflights the new values of surviving ancestors.
 */

/*
 * Validate and classify element, check it against the limits for a node
 * under parent, then allocate an unlinked copy. removed is the encoded size
 * of the subtree that a replacement drops, or zero for an insertion.
 */
OPENTLV_NODISCARD static opentlv_result_t
create_checked(opentlv_document_t *document, const opentlv_document_node_t *parent,
               const opentlv_element_t *element, size_t removed, opentlv_document_node_t **node)
{
    size_t added = 0;
    opentlv_result_t result =
        document->header_size
            ? opentlv_fixed_format_element_size(&document->home.fixed, element, &added)
            : opentlv_value_validate(&element->value);
    if (result != OPENTLV_OK) {
        return result;
    }
    opentlv_kind_t kind;
    result = opentlv_document_classify(document, &element->tag, &kind);
    if (result != OPENTLV_OK) {
        return result;
    }
    /* Children are separate nodes, so a constructed node has no value bytes. */
    if (kind == OPENTLV_KIND_CONSTRUCTED && element->value.size != 0) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (!document->header_size) {
        result = opentlv_document_extent(&document->home, &element->tag, element->value.size, kind,
                                         OPENTLV_FORM_DEFINITE, &added);
        if (result != OPENTLV_OK) {
            return result;
        }
    }
    /* A replacement removes at least one node, and only it removes bytes.
     * The document holds that node, so the count cannot wrap. */
    const size_t nodes = removed == 0 ? document->nodes : document->nodes - 1;
    result = opentlv_document_check_limits(document, parent, kind, added, removed, nodes);
    if (result != OPENTLV_OK) {
        return result;
    }
    /* A node built from a caller's element has no source location. */
    const opentlv_document_source_location_t none = {0, 0};
    return opentlv_document_node_create(document, element, kind, added, &none, node);
}

opentlv_result_t opentlv_document_insert(opentlv_document_t *document,
                                         const opentlv_document_node_t *parent,
                                         const opentlv_document_node_t *before,
                                         const opentlv_element_t *element,
                                         const opentlv_document_node_t **node)
{
    if (!document || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_invalid_position(document, parent, before)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_document_node_t *created;
    const opentlv_result_t result = create_checked(document, parent, element, 0, &created);
    if (result != OPENTLV_OK) {
        return result;
    }
    /* The document owns its nodes, so it may modify them through its handles. */
    (void)opentlv_document_resize(document, (opentlv_document_node_t *)parent,
                                  opentlv_document_node_encoded_size(created), 0, 1);
    opentlv_document_node_link(document, (opentlv_document_node_t *)parent,
                               (opentlv_document_node_t *)before, created, 1);
    ++document->revision;
    if (node) {
        *node = created;
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_erase(opentlv_document_t *document,
                                        const opentlv_document_node_t *node)
{
    if (!document || !node) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_document_node_t *target = (opentlv_document_node_t *)node;
    const size_t removed = opentlv_document_node_encoded_size(target);
    const opentlv_result_t result =
        opentlv_document_resize(document, target->parent, 0, removed, 0);
    if (result != OPENTLV_OK) {
        return result;
    }
    (void)opentlv_document_resize(document, target->parent, 0, removed, 1);
    opentlv_document_node_unlink(document, target);
    document->nodes -= opentlv_document_release_subtree(document, target);
    ++document->revision;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_replace(opentlv_document_t *document,
                                          const opentlv_document_node_t *node,
                                          const opentlv_element_t *element,
                                          const opentlv_document_node_t **replacement)
{
    if (!document || !node || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_document_node_t *target = (opentlv_document_node_t *)node;
    opentlv_document_node_t *created;
    /* Copy element, which may borrow target's bytes, before releasing target.
     * A node's encoded size includes its header, so removed is never zero. */
    const opentlv_result_t result = create_checked(
        document, target->parent, element, opentlv_document_node_encoded_size(target), &created);
    if (result != OPENTLV_OK) {
        return result;
    }
    (void)opentlv_document_resize(document, target->parent,
                                  opentlv_document_node_encoded_size(created),
                                  opentlv_document_node_encoded_size(target), 1);
    opentlv_document_node_replace(document, target, created, 1);
    ++document->revision;
    if (replacement) {
        *replacement = created;
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_set_form(opentlv_document_t *document,
                                           const opentlv_document_node_t *node, opentlv_form_t form)
{
    if (!document || !node) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (form == node->form) {
        return OPENTLV_OK;
    }
    if (node->kind != OPENTLV_KIND_CONSTRUCTED) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_tag_t tag = {opentlv_document_node_bytes(node), node->tag_size};
    size_t extent;
    opentlv_result_t result =
        opentlv_document_extent(&document->home, &tag, node->value_size, node->kind, form, &extent);
    if (result != OPENTLV_OK) {
        return result;
    }
    const size_t old = opentlv_document_node_encoded_size(node);
    result = opentlv_document_resize(document, node->parent, extent, old, 0);
    if (result != OPENTLV_OK) {
        return result;
    }
    (void)opentlv_document_resize(document, node->parent, extent, old, 1);
    opentlv_document_node_t *target = (opentlv_document_node_t *)node;
    target->form = form;
    target->framing_size = extent - target->value_size;
    ++document->revision;
    return OPENTLV_OK;
}
