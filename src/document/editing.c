// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/document.h"
#include "internal/storage.h"

/*
 * Insertion and replacement validate the element and every limit, then
 * allocate the new node, and only then change the tree. Nothing after the
 * allocation can fail, so a failed call leaves the document as it was.
 * Erasing cannot fail after its argument checks.
 */

/*
 * Check depth, wire lengths and limits for a new node of the given kind and
 * encoded size under parent, as if removed bytes had already left parent's
 * ancestors and the document. A replacement removes at least the node it
 * replaces, so only an insertion can add to the live nodes.
 */
static tlv_result_t check_limits(const tlv_document_t *document, const tlv_node_t *parent,
                                 tlv_kind_t kind, size_t added, size_t removed, int adds_node)
{
    /* One climb finds the new node's depth and its outermost ancestor. */
    size_t depth = 0;
    const tlv_node_t *outermost = NULL;
    for (const tlv_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        ++depth;
        outermost = ancestor;
    }
    if (kind == TLV_KIND_CONSTRUCTED && depth >= document->max_depth) {
        return TLV_ERR_DEPTH;
    }
    if (outermost) {
        /* The outermost ancestor has the longest value, as in the Tree Writer.
         * It contains the removed bytes, so the subtraction cannot wrap. */
        const tlv_size_t length = outermost->value_size - removed;
        const tlv_size_t limit = TLV_SIZE_MAX >> (8 * (8 - document->format.length.size));
        if (added > limit || length > limit - added) {
            return TLV_ERR_INVALID_LENGTH;
        }
        if (length + added > SIZE_MAX - document->header_size) {
            return TLV_ERR_OVERFLOW;
        }
    }
    if (adds_node && document->nodes >= document->max_nodes) {
        return TLV_ERR_LIMIT;
    }
    /* The document's size contains the removed bytes. A sum above SIZE_MAX
     * exceeds max_size too, so the order of these comparisons avoids it. */
    const size_t size = document->size - removed;
    if (added > document->max_size || size > document->max_size - added) {
        return TLV_ERR_LIMIT;
    }
    return TLV_OK;
}

/*
 * Validate and classify element, check it against the limits for a node
 * under parent, then allocate an unlinked copy. removed is the encoded size
 * of the subtree that a replacement drops, or zero for an insertion.
 */
static tlv_result_t create_checked(tlv_document_t *document, const tlv_node_t *parent,
                                   const tlv_element_t *element, size_t removed, tlv_node_t **node)
{
    size_t added;
    tlv_result_t result = tlv_fixed_element_size(&document->format, element, &added);
    if (result != TLV_OK) {
        return result;
    }
    tlv_kind_t kind;
    result = tlv_classify(&document->classifier, &element->tag, &kind);
    if (result != TLV_OK) {
        return result;
    }
    /* Children are separate nodes, so a constructed node has no value bytes. */
    if (kind == TLV_KIND_CONSTRUCTED && element->value.size != 0) {
        return TLV_ERR_INVALID_ARG;
    }
    result = check_limits(document, parent, kind, added, removed, removed == 0);
    if (result != TLV_OK) {
        return result;
    }
    return node_create(document, element, kind, node);
}

tlv_result_t tlv_document_insert(tlv_document_t *document, const tlv_node_t *parent,
                                 const tlv_node_t *before, const tlv_element_t *element,
                                 const tlv_node_t **node)
{
    if (!document || !element) {
        return TLV_ERR_NULL_ARG;
    }
    /* before must be a child of parent, or a root when parent is null. */
    if (node_foreign(document, parent) || node_foreign(document, before) ||
        (parent && parent->kind != TLV_KIND_CONSTRUCTED) || (before && before->parent != parent)) {
        return TLV_ERR_INVALID_ARG;
    }
    tlv_node_t *created;
    const tlv_result_t result = create_checked(document, parent, element, 0, &created);
    if (result != TLV_OK) {
        return result;
    }
    /* The document owns its nodes, so it may modify them through its handles. */
    node_link(document, (tlv_node_t *)parent, (tlv_node_t *)before, created);
    ++document->revision;
    if (node) {
        *node = created;
    }
    return TLV_OK;
}

tlv_result_t tlv_document_erase(tlv_document_t *document, const tlv_node_t *node)
{
    if (!document || !node) {
        return TLV_ERR_NULL_ARG;
    }
    if (node_foreign(document, node)) {
        return TLV_ERR_INVALID_ARG;
    }
    tlv_node_t *target = (tlv_node_t *)node;
    node_unlink(document, target);
    document->nodes -= release_subtree(document, target);
    ++document->revision;
    return TLV_OK;
}

tlv_result_t tlv_document_replace(tlv_document_t *document, const tlv_node_t *node,
                                  const tlv_element_t *element, const tlv_node_t **replacement)
{
    if (!document || !node || !element) {
        return TLV_ERR_NULL_ARG;
    }
    if (node_foreign(document, node)) {
        return TLV_ERR_INVALID_ARG;
    }
    tlv_node_t *target = (tlv_node_t *)node;
    tlv_node_t *created;
    /* Copy element, which may borrow target's bytes, before releasing target.
     * A node's encoded size includes its header, so removed is never zero. */
    const tlv_result_t result = create_checked(document, target->parent, element,
                                               node_encoded_size(document, target), &created);
    if (result != TLV_OK) {
        return result;
    }
    tlv_node_t *parent = target->parent;
    tlv_node_t *before = target->next;
    node_unlink(document, target);
    document->nodes -= release_subtree(document, target);
    node_link(document, parent, before, created);
    ++document->revision;
    if (replacement) {
        *replacement = created;
    }
    return TLV_OK;
}
