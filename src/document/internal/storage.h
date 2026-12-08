// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_INTERNAL_STORAGE_H
#define OPENTLV_DOCUMENT_INTERNAL_STORAGE_H

#include "opentlv/document/document.h"
#include <string.h>

/*
 * A node occupies one block: this record, then its tag, then a primitive's
 * payload. The bytes never move while the node is linked.
 */
struct tlv_node {
    const tlv_document_t *document; /* Owner, compared to reject foreign handles. */
    tlv_node_t *parent;             /* Null for a root. */
    tlv_node_t *prev;
    tlv_node_t *next;
    tlv_node_t *first_child;
    tlv_node_t *last_child;
    size_t value_size; /* A primitive's payload bytes, or the encoded size of the children. */
    tlv_kind_t kind;
};

struct tlv_document {
    tlv_fixed_format_t format;
    tlv_classifier_t classifier;
    tlv_allocator_t allocator; /* Copied, so the caller's record may expire. */
    size_t max_depth;
    size_t max_nodes;
    size_t max_size;
    size_t header_size; /* Tag width plus length width. */
    tlv_node_t *first;  /* First root. */
    tlv_node_t *last;   /* Last root. */
    size_t nodes;       /* Live nodes. */
    size_t size;        /* Bytes in the document's encoding. */
    uint64_t revision;
};

static inline void *document_allocate(tlv_document_t *document, size_t size)
{
    return document->allocator.allocate(document->allocator.context, size);
}

static inline void document_release(tlv_document_t *document, void *block, size_t size)
{
    document->allocator.release(document->allocator.context, block, size);
}

/* A null handle names the root sequence or no position, never a node. */
static inline int node_foreign(const tlv_document_t *document, const tlv_node_t *node)
{
    return node && node->document != document;
}

/* The bytes the node and its descendants occupy in the document's encoding. */
static inline size_t node_encoded_size(const tlv_document_t *document, const tlv_node_t *node)
{
    return document->header_size + node->value_size;
}

/* The owned tag. A primitive's payload follows it. */
static inline const uint8_t *node_bytes(const tlv_node_t *node)
{
    return (const uint8_t *)(node + 1);
}

/* The size requested for the node's block. node_create checked that it fits. */
static inline size_t node_block_size(const tlv_document_t *document, const tlv_node_t *node)
{
    const size_t payload = node->kind == TLV_KIND_PRIMITIVE ? node->value_size : 0;
    return sizeof(tlv_node_t) + document->format.identifier.size + payload;
}

/*
 * Allocate an unlinked node holding copies of element's tag and, for a
 * primitive, its payload. The caller has validated the element: the tag has
 * the format's width and a primitive's payload count fits size_t. A
 * constructed node copies no value. element may borrow another node's bytes.
 * On failure nothing is allocated and *node is unchanged.
 */
static inline tlv_result_t node_create(tlv_document_t *document, const tlv_element_t *element,
                                       tlv_kind_t kind, tlv_node_t **node)
{
    const size_t tag_size = document->format.identifier.size;
    const size_t payload = kind == TLV_KIND_PRIMITIVE ? (size_t)element->value.size : 0;
    /* size_t cannot describe the block, so no allocator can supply it. */
    if (tag_size > SIZE_MAX - sizeof(tlv_node_t) ||
        payload > SIZE_MAX - sizeof(tlv_node_t) - tag_size) {
        return TLV_ERR_ALLOCATION;
    }
    tlv_node_t *created =
        (tlv_node_t *)document_allocate(document, sizeof(tlv_node_t) + tag_size + payload);
    if (!created) {
        return TLV_ERR_ALLOCATION;
    }
    uint8_t *bytes = (uint8_t *)(created + 1);
    memcpy(bytes, element->tag.data, tag_size);
    if (payload != 0) {
        memcpy(bytes + tag_size, element->value.data, payload);
    }
    created->document = document;
    created->parent = NULL;
    created->prev = NULL;
    created->next = NULL;
    created->first_child = NULL;
    created->last_child = NULL;
    created->value_size = payload;
    created->kind = kind;
    *node = created;
    return TLV_OK;
}

/*
 * Link a new childless node into parent, or among the roots when parent is
 * null, before before, or last when before is null. Add the node's encoded
 * size to every ancestor and to the document, and count the node. The caller
 * has checked the parent, position and limits, so no sum overflows.
 */
static inline void node_link(tlv_document_t *document, tlv_node_t *parent, tlv_node_t *before,
                             tlv_node_t *node)
{
    tlv_node_t **first = parent ? &parent->first_child : &document->first;
    tlv_node_t **last = parent ? &parent->last_child : &document->last;
    const size_t size = node_encoded_size(document, node);
    node->parent = parent;
    node->prev = before ? before->prev : *last;
    node->next = before;
    if (node->prev) {
        node->prev->next = node;
    } else {
        *first = node;
    }
    if (before) {
        before->prev = node;
    } else {
        *last = node;
    }
    for (tlv_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        ancestor->value_size += size;
    }
    document->size += size;
    ++document->nodes;
}

/*
 * Unlink node from its parent, or from the roots, and from its siblings.
 * Subtract the subtree's encoded size from every ancestor and from the
 * document. The node count is left to the caller, which learns it from
 * release_subtree. node keeps its parent link and its descendants.
 */
static inline void node_unlink(tlv_document_t *document, tlv_node_t *node)
{
    tlv_node_t *parent = node->parent;
    tlv_node_t **first = parent ? &parent->first_child : &document->first;
    tlv_node_t **last = parent ? &parent->last_child : &document->last;
    const size_t size = node_encoded_size(document, node);
    if (node->prev) {
        node->prev->next = node->next;
    } else {
        *first = node->next;
    }
    if (node->next) {
        node->next->prev = node->prev;
    } else {
        *last = node->prev;
    }
    for (tlv_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        ancestor->value_size -= size;
    }
    document->size -= size;
}

/*
 * Release node and its descendants, each child before its parent, without
 * recursion, and return the number of released nodes. node must be a root
 * of the released nodes: either the caller has unlinked it from its parent
 * and siblings and adjusted the sizes, or the caller is discarding the
 * whole tree. The function reads and writes only node and its descendants,
 * so every surviving node keeps its links. Released nodes' links are left
 * stale because nothing reads them again.
 */
static inline size_t release_subtree(tlv_document_t *document, tlv_node_t *node)
{
    tlv_node_t *current = node;
    size_t released = 0;
    for (;;) {
        while (current->first_child) {
            current = current->first_child;
        }
        tlv_node_t *parent = current->parent;
        const int done = current == node;
        if (!done) {
            /* parent is inside the subtree and released later in this call.
             * Released children are dropped, so current is its first child. */
            parent->first_child = current->next;
        }
        document_release(document, current, node_block_size(document, current));
        ++released;
        if (done) {
            return released;
        }
        current = parent;
    }
}

#endif /* OPENTLV_DOCUMENT_INTERNAL_STORAGE_H */
