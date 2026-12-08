// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/document.h"
#include "internal/storage.h"
#include <string.h>

/*
 * Navigation, lookup and reading follow the stored links and bytes. They
 * never allocate, release, classify or write to the document.
 */

/* A null handle names the root sequence or no position, never a node. */
static int foreign(const tlv_document_t *document, const tlv_node_t *node)
{
    return node && node->document != document;
}

/* The checks of a read that requires a node and an output, in contract order. */
static tlv_result_t check_node(const tlv_document_t *document, const tlv_node_t *node,
                               const void *output)
{
    if (!document || !node || !output) {
        return TLV_ERR_NULL_ARG;
    }
    return foreign(document, node) ? TLV_ERR_INVALID_ARG : TLV_OK;
}

/* The checks of a read whose parent may be null for the roots. */
static tlv_result_t check_parent(const tlv_document_t *document, const tlv_node_t *parent,
                                 const void *output)
{
    if (!document || !output) {
        return TLV_ERR_NULL_ARG;
    }
    return foreign(document, parent) ? TLV_ERR_INVALID_ARG : TLV_OK;
}

/* A primitive node never links children, so both of its ends are null. */
static const tlv_node_t *first_of(const tlv_document_t *document, const tlv_node_t *parent)
{
    return parent ? parent->first_child : document->first;
}

tlv_result_t tlv_document_first_child(const tlv_document_t *document, const tlv_node_t *parent,
                                      const tlv_node_t **child)
{
    const tlv_result_t result = check_parent(document, parent, child);
    if (result == TLV_OK) {
        *child = first_of(document, parent);
    }
    return result;
}

tlv_result_t tlv_document_last_child(const tlv_document_t *document, const tlv_node_t *parent,
                                     const tlv_node_t **child)
{
    const tlv_result_t result = check_parent(document, parent, child);
    if (result == TLV_OK) {
        *child = parent ? parent->last_child : document->last;
    }
    return result;
}

tlv_result_t tlv_document_next_sibling(const tlv_document_t *document, const tlv_node_t *node,
                                       const tlv_node_t **sibling)
{
    const tlv_result_t result = check_node(document, node, sibling);
    if (result == TLV_OK) {
        *sibling = node->next;
    }
    return result;
}

tlv_result_t tlv_document_prev_sibling(const tlv_document_t *document, const tlv_node_t *node,
                                       const tlv_node_t **sibling)
{
    const tlv_result_t result = check_node(document, node, sibling);
    if (result == TLV_OK) {
        *sibling = node->prev;
    }
    return result;
}

tlv_result_t tlv_document_parent(const tlv_document_t *document, const tlv_node_t *node,
                                 const tlv_node_t **parent)
{
    const tlv_result_t result = check_node(document, node, parent);
    if (result == TLV_OK) {
        *parent = node->parent;
    }
    return result;
}

tlv_result_t tlv_document_kind(const tlv_document_t *document, const tlv_node_t *node,
                               tlv_kind_t *kind)
{
    const tlv_result_t result = check_node(document, node, kind);
    if (result == TLV_OK) {
        *kind = node->kind;
    }
    return result;
}

tlv_result_t tlv_document_element(const tlv_document_t *document, const tlv_node_t *node,
                                  tlv_element_t *element)
{
    const tlv_result_t result = check_node(document, node, element);
    if (result != TLV_OK) {
        return result;
    }
    const size_t tag_size = document->format.identifier.size;
    element->tag.data = node_bytes(node);
    element->tag.size = tag_size;
    element->value.data = NULL;
    element->value.size = 0;
    if (node->kind == TLV_KIND_PRIMITIVE) {
        /* The payload follows the tag, even when it is empty. */
        element->value.data = node_bytes(node) + tag_size;
        element->value.size = node->value_size;
    }
    return TLV_OK;
}

tlv_result_t tlv_document_find_child(const tlv_document_t *document, const tlv_node_t *parent,
                                     const tlv_node_t *after, const tlv_tag_t *tag,
                                     const tlv_node_t **match)
{
    if (!document || !tag || !match) {
        return TLV_ERR_NULL_ARG;
    }
    /* after must be a direct child of parent, or a root when parent is null. */
    if (foreign(document, parent) || foreign(document, after) ||
        (after && after->parent != parent)) {
        return TLV_ERR_INVALID_ARG;
    }
    /* The tag is checked in the order of tlv_fixed_element_size. */
    if (!tag->data && tag->size != 0) {
        return TLV_ERR_NULL_ARG;
    }
    /* A valid format has a positive tag width, so a null tag never has it. */
    const size_t tag_size = document->format.identifier.size;
    if (!tag->data || tag->size != tag_size) {
        return TLV_ERR_INVALID_TAG_SIZE;
    }
    const tlv_node_t *child = after ? after->next : first_of(document, parent);
    while (child && memcmp(node_bytes(child), tag->data, tag_size) != 0) {
        child = child->next;
    }
    *match = child;
    return TLV_OK;
}
