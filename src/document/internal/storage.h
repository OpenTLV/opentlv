// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_INTERNAL_STORAGE_H
#define OPENTLV_DOCUMENT_INTERNAL_STORAGE_H

#include "opentlv/document/document.h"
#include "opentlv/document/import.h"
#include <string.h>

/*
 * A node occupies one block: this record, then its tag, then a primitive's
 * payload. In a document that records source locations, a
 * tlv_source_location_t follows the payload. It may be unaligned, so it is
 * copied in and out. The bytes never move while the node is linked.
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
    size_t header_size;   /* Tag width plus length width. */
    size_t location_size; /* Bytes of a node's location, or zero without locations. */
    tlv_node_t *first;    /* First root. */
    tlv_node_t *last;     /* Last root. */
    size_t nodes;         /* Live nodes. */
    size_t size;          /* Bytes in the document's encoding. */
    uint64_t revision;
};

/* A builder owns its unfinished document until finish publishes it. */
struct tlv_document_builder {
    tlv_document_t *document;  /* Null once finish has published the document. */
    tlv_node_t *open;          /* The innermost open node, or null between roots. */
    tlv_allocator_t allocator; /* Releases the builder after its document is gone. */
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

static inline int invalid_position(const tlv_document_t *document, const tlv_node_t *parent,
                                   const tlv_node_t *before)
{
    return node_foreign(document, parent) || node_foreign(document, before) ||
           (parent && parent->kind != TLV_KIND_CONSTRUCTED) || (before && before->parent != parent);
}

/* The bytes the node and its descendants occupy in the document's encoding. */
static inline size_t node_encoded_size(const tlv_document_t *document, const tlv_node_t *node)
{
    return document->header_size + node->value_size;
}

/* Count root and its descendants without recursion. */
static inline size_t subtree_nodes(const tlv_node_t *root)
{
    size_t nodes = 1;
    const tlv_node_t *node = root;
    for (;;) {
        if (node->first_child) {
            node = node->first_child;
        } else {
            while (node != root && !node->next) {
                node = node->parent;
            }
            if (node == root) {
                return nodes;
            }
            node = node->next;
        }
        ++nodes;
    }
}

/* The owned tag. A primitive's payload follows it. */
static inline const uint8_t *node_bytes(const tlv_node_t *node)
{
    return (const uint8_t *)(node + 1);
}

/* The bytes of the node's block after the record: the tag and a primitive's payload. */
static inline size_t node_bytes_size(const tlv_document_t *document, const tlv_node_t *node)
{
    const size_t payload = node->kind == TLV_KIND_PRIMITIVE ? node->value_size : 0;
    return document->format.identifier.size + payload;
}

/* The size requested for the node's block. node_create checked that it fits. */
static inline size_t node_block_size(const tlv_document_t *document, const tlv_node_t *node)
{
    return sizeof(tlv_node_t) + node_bytes_size(document, node) + document->location_size;
}

/* The node's recorded location. A document without locations has none. */
static inline tlv_source_location_t node_location(const tlv_document_t *document,
                                                  const tlv_node_t *node)
{
    tlv_source_location_t location = {0, 0};
    if (document->location_size != 0) {
        memcpy(&location, node_bytes(node) + node_bytes_size(document, node), sizeof location);
    }
    return location;
}

/*
 * Allocate an unlinked node holding copies of element's tag and, for a
 * primitive, its payload. The caller has validated the element: the tag has
 * the format's width and a primitive's payload count fits size_t. A
 * constructed node copies no value. element may borrow another node's bytes.
 * A document that records locations stores location, which is zero for a
 * node without one. On failure nothing is allocated and *node is unchanged.
 */
static inline tlv_result_t node_create(tlv_document_t *document, const tlv_element_t *element,
                                       tlv_kind_t kind, const tlv_source_location_t *location,
                                       tlv_node_t **node)
{
    const size_t tag_size = document->format.identifier.size;
    const size_t payload = kind == TLV_KIND_PRIMITIVE ? (size_t)element->value.size : 0;
    /* The record and a location are a few words, so their sum cannot wrap. */
    const size_t fixed = sizeof(tlv_node_t) + document->location_size;
    /* size_t cannot describe the block, so no allocator can supply it. */
    if (tag_size > SIZE_MAX - fixed || payload > SIZE_MAX - fixed - tag_size) {
        return TLV_ERR_ALLOCATION;
    }
    tlv_node_t *created = (tlv_node_t *)document_allocate(document, fixed + tag_size + payload);
    if (!created) {
        return TLV_ERR_ALLOCATION;
    }
    uint8_t *bytes = (uint8_t *)(created + 1);
    memcpy(bytes, element->tag.data, tag_size);
    if (payload != 0) {
        memcpy(bytes + tag_size, element->value.data, payload);
    }
    /* Copies nothing in a document without locations. */
    memcpy(bytes + tag_size + payload, location, document->location_size);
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
 * Check depth, wire lengths and limits for a new node of the given kind and
 * encoded size under parent, or among the roots when parent is null, as if
 * removed bytes had already left parent's ancestors and the document. nodes
 * counts the live nodes that the new node joins. A replacement removes at
 * least the node it replaces, so it passes one fewer than the document holds.
 */
static inline tlv_result_t check_limits(const tlv_document_t *document, const tlv_node_t *parent,
                                        tlv_kind_t kind, size_t added, size_t removed, size_t nodes)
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
    if (nodes >= document->max_nodes) {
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
 * Add a newly linked subtree's encoded size to every ancestor and to the
 * document, and count its nodes. The caller has checked the limits, so no sum
 * overflows.
 */
static inline void node_count(tlv_document_t *document, tlv_node_t *node, size_t nodes)
{
    const size_t size = node_encoded_size(document, node);
    for (tlv_node_t *ancestor = node->parent; ancestor; ancestor = ancestor->parent) {
        ancestor->value_size += size;
    }
    document->size += size;
    document->nodes += nodes;
}

/*
 * Link a detached subtree as the last child of parent, or as the last root
 * when parent is null, and count its nodes.
 */
static inline void node_append(tlv_document_t *document, tlv_node_t *parent, tlv_node_t *node,
                               size_t nodes)
{
    tlv_node_t **first = parent ? &parent->first_child : &document->first;
    tlv_node_t **last = parent ? &parent->last_child : &document->last;
    node->parent = parent;
    node->prev = *last;
    node->next = NULL;
    if (*last) {
        (*last)->next = node;
    } else {
        *first = node;
    }
    *last = node;
    node_count(document, node, nodes);
}

/*
 * Link a detached subtree into parent, or among the roots when parent is
 * null, before before, or last when before is null, and count its nodes.
 * The caller has checked the parent and the position.
 */
static inline void node_link(tlv_document_t *document, tlv_node_t *parent, tlv_node_t *before,
                             tlv_node_t *node, size_t nodes)
{
    if (!before) {
        node_append(document, parent, node, nodes);
        return;
    }
    tlv_node_t **first = parent ? &parent->first_child : &document->first;
    node->parent = parent;
    node->prev = before->prev;
    node->next = before;
    if (before->prev) {
        before->prev->next = node;
    } else {
        *first = node;
    }
    before->prev = node;
    node_count(document, node, nodes);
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

/* Commit a prepared replacement in the old subtree's position. */
static inline void node_replace(tlv_document_t *document, tlv_node_t *target, tlv_node_t *node,
                                size_t nodes)
{
    tlv_node_t *parent = target->parent;
    tlv_node_t *before = target->next;
    node_unlink(document, target);
    document->nodes -= release_subtree(document, target);
    node_link(document, parent, before, node, nodes);
}

#endif /* OPENTLV_DOCUMENT_INTERNAL_STORAGE_H */
