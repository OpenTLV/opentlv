// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/document.h"
#include "internal/storage.h"
#include <string.h>

/*
 * Navigation, lookup and reading follow the stored links and bytes. They
 * never allocate, release, classify or write to the document.
 */

/* The checks of a read that requires a node and an output, in contract order. */
OPENTLV_NODISCARD static opentlv_result_t check_node(const opentlv_document_t *document,
                                                     const opentlv_document_node_t *node,
                                                     const void *output)
{
    if (!document || !node || !output) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return opentlv_document_node_foreign(document, node) ? OPENTLV_ERR_INVALID_ARG : OPENTLV_OK;
}

/* The checks of a read whose parent may be null for the roots. */
OPENTLV_NODISCARD static opentlv_result_t check_parent(const opentlv_document_t *document,
                                                       const opentlv_document_node_t *parent,
                                                       const void *output)
{
    if (!document || !output) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return opentlv_document_node_foreign(document, parent) ? OPENTLV_ERR_INVALID_ARG : OPENTLV_OK;
}

/* A primitive node never links children, so both of its ends are null. */
OPENTLV_NODISCARD static const opentlv_document_node_t *
first_of(const opentlv_document_t *document, const opentlv_document_node_t *parent)
{
    return parent ? parent->first_child : document->first;
}

opentlv_result_t opentlv_document_first_child(const opentlv_document_t *document,
                                              const opentlv_document_node_t *parent,
                                              const opentlv_document_node_t **child)
{
    const opentlv_result_t result = check_parent(document, parent, child);
    if (result == OPENTLV_OK) {
        *child = first_of(document, parent);
    }
    return result;
}

opentlv_result_t opentlv_document_last_child(const opentlv_document_t *document,
                                             const opentlv_document_node_t *parent,
                                             const opentlv_document_node_t **child)
{
    const opentlv_result_t result = check_parent(document, parent, child);
    if (result == OPENTLV_OK) {
        *child = parent ? parent->last_child : document->last;
    }
    return result;
}

opentlv_result_t opentlv_document_next_sibling(const opentlv_document_t *document,
                                               const opentlv_document_node_t *node,
                                               const opentlv_document_node_t **sibling)
{
    const opentlv_result_t result = check_node(document, node, sibling);
    if (result == OPENTLV_OK) {
        *sibling = node->next;
    }
    return result;
}

opentlv_result_t opentlv_document_prev_sibling(const opentlv_document_t *document,
                                               const opentlv_document_node_t *node,
                                               const opentlv_document_node_t **sibling)
{
    const opentlv_result_t result = check_node(document, node, sibling);
    if (result == OPENTLV_OK) {
        *sibling = node->prev;
    }
    return result;
}

opentlv_result_t opentlv_document_parent(const opentlv_document_t *document,
                                         const opentlv_document_node_t *node,
                                         const opentlv_document_node_t **parent)
{
    const opentlv_result_t result = check_node(document, node, parent);
    if (result == OPENTLV_OK) {
        *parent = node->parent;
    }
    return result;
}

opentlv_result_t opentlv_document_kind(const opentlv_document_t *document,
                                       const opentlv_document_node_t *node, opentlv_kind_t *kind)
{
    const opentlv_result_t result = check_node(document, node, kind);
    if (result == OPENTLV_OK) {
        *kind = node->kind;
    }
    return result;
}

opentlv_result_t opentlv_document_element(const opentlv_document_t *document,
                                          const opentlv_document_node_t *node,
                                          opentlv_element_t *element)
{
    const opentlv_result_t result = check_node(document, node, element);
    if (result != OPENTLV_OK) {
        return result;
    }
    const size_t tag_size = node->tag_size;
    element->tag.data = opentlv_document_node_bytes(node);
    element->tag.size = tag_size;
    element->value.data = NULL;
    element->value.size = 0;
    if (node->kind == OPENTLV_KIND_PRIMITIVE) {
        /* The payload follows the tag, even when it is empty. */
        element->value.data = opentlv_document_node_bytes(node) + tag_size;
        element->value.size = node->value_size;
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_find_child(const opentlv_document_t *document,
                                             const opentlv_document_node_t *parent,
                                             const opentlv_document_node_t *after,
                                             const opentlv_tag_t *tag,
                                             const opentlv_document_node_t **match)
{
    if (!document || !tag || !match) {
        return OPENTLV_ERR_NULL_ARG;
    }
    /* after must be a direct child of parent, or a root when parent is null. */
    if (opentlv_document_node_foreign(document, parent) ||
        opentlv_document_node_foreign(document, after) || (after && after->parent != parent)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    /* The tag is checked in the order of opentlv_fixed_format_element_size. */
    if (!tag->data && tag->size != 0) {
        return OPENTLV_ERR_NULL_ARG;
    }
    /* A valid format has a positive tag width, so a null tag never has it. */
    const size_t tag_size = tag->size;
    if (!tag_size || (document->header_size && tag_size != document->home.fixed.identifier.size)) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    const opentlv_document_node_t *child = after ? after->next : first_of(document, parent);
    while (child && (child->tag_size != tag_size ||
                     memcmp(opentlv_document_node_bytes(child), tag->data, tag_size) != 0)) {
        child = child->next;
    }
    *match = child;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_node_form(const opentlv_document_t *document,
                                            const opentlv_document_node_t *node,
                                            opentlv_form_t *form)
{
    const opentlv_result_t result = check_node(document, node, form);
    if (result == OPENTLV_OK) {
        *form = node->form;
    }
    return result;
}
