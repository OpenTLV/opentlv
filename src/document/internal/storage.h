// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_INTERNAL_STORAGE_H
#define OPENTLV_DOCUMENT_INTERNAL_STORAGE_H

#include "opentlv/document/document.h"
#include "opentlv/document/import.h"
#include <string.h>

/*
 * A node occupies one block: this record, then its tag, then a primitive's
 * payload. In a document that records source locations, an
 * opentlv_document_source_location_t follows the payload. It may be unaligned, so it is
 * copied in and out. The bytes never move while the node is linked.
 */
struct opentlv_document_node {
    const opentlv_document_t *document; /* Owner, compared to reject foreign handles. */
    opentlv_document_node_t *parent;    /* Null for a root. */
    opentlv_document_node_t *prev;
    opentlv_document_node_t *next;
    opentlv_document_node_t *first_child;
    opentlv_document_node_t *last_child;
    size_t value_size; /* A primitive's payload bytes, or the encoded size of the children. */
    opentlv_kind_t kind;
};

struct opentlv_document {
    opentlv_fixed_format_t format;
    opentlv_classifier_t classifier;
    opentlv_allocator_t allocator; /* Copied, so the caller's record may expire. */
    size_t max_depth;
    size_t max_nodes;
    size_t max_size;
    size_t header_size;             /* Tag width plus length width. */
    size_t location_size;           /* Bytes of a node's location, or zero without locations. */
    opentlv_document_node_t *first; /* First root. */
    opentlv_document_node_t *last;  /* Last root. */
    size_t nodes;                   /* Live nodes. */
    size_t size;                    /* Bytes in the document's encoding. */
    uint64_t revision;
};

/* A builder owns its unfinished document until finish publishes it. */
struct opentlv_document_builder {
    opentlv_document_t *document;  /* Null once finish has published the document. */
    opentlv_document_node_t *open; /* The innermost open node, or null between roots. */
    opentlv_allocator_t allocator; /* Releases the builder after its document is gone. */
};

OPENTLV_NODISCARD static inline void *opentlv_document_allocate(opentlv_document_t *document,
                                                                size_t size)
{
    return document->allocator.allocate(document->allocator.context, size);
}

static inline void opentlv_document_release(opentlv_document_t *document, void *block, size_t size)
{
    document->allocator.release(document->allocator.context, block, size);
}

/* A null handle names the root sequence or no position, never a node. */
OPENTLV_NODISCARD static inline int
opentlv_document_node_foreign(const opentlv_document_t *document,
                              const opentlv_document_node_t *node)
{
    return node && node->document != document;
}

OPENTLV_NODISCARD static inline int
opentlv_document_invalid_position(const opentlv_document_t *document,
                                  const opentlv_document_node_t *parent,
                                  const opentlv_document_node_t *before)
{
    return opentlv_document_node_foreign(document, parent) ||
           opentlv_document_node_foreign(document, before) ||
           (parent && parent->kind != OPENTLV_KIND_CONSTRUCTED) ||
           (before && before->parent != parent);
}

/* The bytes the node and its descendants occupy in the document's encoding. */
OPENTLV_NODISCARD static inline size_t
opentlv_document_node_encoded_size(const opentlv_document_t *document,
                                   const opentlv_document_node_t *node)
{
    return document->header_size + node->value_size;
}

/* Count root and its descendants without recursion. */
OPENTLV_NODISCARD static inline size_t
opentlv_document_subtree_nodes(const opentlv_document_node_t *root)
{
    size_t nodes = 1;
    const opentlv_document_node_t *node = root;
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
OPENTLV_NODISCARD static inline const uint8_t *
opentlv_document_node_bytes(const opentlv_document_node_t *node)
{
    return (const uint8_t *)(node + 1);
}

/* The bytes of the node's block after the record: the tag and a primitive's payload. */
OPENTLV_NODISCARD static inline size_t
opentlv_document_node_bytes_size(const opentlv_document_t *document,
                                 const opentlv_document_node_t *node)
{
    const size_t payload = node->kind == OPENTLV_KIND_PRIMITIVE ? node->value_size : 0;
    return document->format.identifier.size + payload;
}

/* The size requested for the node's block. opentlv_document_node_create checked that it fits. */
OPENTLV_NODISCARD static inline size_t
opentlv_document_node_block_size(const opentlv_document_t *document,
                                 const opentlv_document_node_t *node)
{
    return sizeof(opentlv_document_node_t) + opentlv_document_node_bytes_size(document, node) +
           document->location_size;
}

/* The node's recorded location. A document without locations has none. */
OPENTLV_NODISCARD static inline opentlv_document_source_location_t
opentlv_document_node_location(const opentlv_document_t *document,
                               const opentlv_document_node_t *node)
{
    opentlv_document_source_location_t location = {0, 0};
    if (document->location_size != 0) {
        memcpy(&location,
               opentlv_document_node_bytes(node) + opentlv_document_node_bytes_size(document, node),
               sizeof location);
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
OPENTLV_NODISCARD static inline opentlv_result_t opentlv_document_node_create(
    opentlv_document_t *document, const opentlv_element_t *element, opentlv_kind_t kind,
    const opentlv_document_source_location_t *location, opentlv_document_node_t **node)
{
    const size_t tag_size = document->format.identifier.size;
    const size_t payload = kind == OPENTLV_KIND_PRIMITIVE ? (size_t)element->value.size : 0;
    /* The record and a location are a few words, so their sum cannot wrap. */
    const size_t fixed = sizeof(opentlv_document_node_t) + document->location_size;
    /* size_t cannot describe the block, so no allocator can supply it. */
    if (tag_size > SIZE_MAX - fixed || payload > SIZE_MAX - fixed - tag_size) {
        return OPENTLV_ERR_ALLOCATION;
    }
    opentlv_document_node_t *created =
        (opentlv_document_node_t *)opentlv_document_allocate(document, fixed + tag_size + payload);
    if (!created) {
        return OPENTLV_ERR_ALLOCATION;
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
    return OPENTLV_OK;
}

/*
 * Check depth, wire lengths and limits for a new node of the given kind and
 * encoded size under parent, or among the roots when parent is null, as if
 * removed bytes had already left parent's ancestors and the document. nodes
 * counts the live nodes that the new node joins. A replacement removes at
 * least the node it replaces, so it passes one fewer than the document holds.
 */
OPENTLV_NODISCARD static inline opentlv_result_t
opentlv_document_check_limits(const opentlv_document_t *document,
                              const opentlv_document_node_t *parent, opentlv_kind_t kind,
                              size_t added, size_t removed, size_t nodes)
{
    /* One climb finds the new node's depth and its outermost ancestor. */
    size_t depth = 0;
    const opentlv_document_node_t *outermost = NULL;
    for (const opentlv_document_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        ++depth;
        outermost = ancestor;
    }
    if (kind == OPENTLV_KIND_CONSTRUCTED && depth >= document->max_depth) {
        return OPENTLV_ERR_DEPTH;
    }
    if (outermost) {
        /* The outermost ancestor has the longest value, as in the Tree Writer.
         * It contains the removed bytes, so the subtraction cannot wrap. */
        const opentlv_size_t length = outermost->value_size - removed;
        const opentlv_size_t limit = OPENTLV_SIZE_MAX >> (8 * (8 - document->format.length.size));
        if (added > limit || length > limit - added) {
            return OPENTLV_ERR_INVALID_LENGTH;
        }
        if (length + added > SIZE_MAX - document->header_size) {
            return OPENTLV_ERR_OVERFLOW;
        }
    }
    if (nodes >= document->max_nodes) {
        return OPENTLV_ERR_LIMIT;
    }
    /* The document's size contains the removed bytes. A sum above SIZE_MAX
     * exceeds max_size too, so the order of these comparisons avoids it. */
    const size_t size = document->size - removed;
    if (added > document->max_size || size > document->max_size - added) {
        return OPENTLV_ERR_LIMIT;
    }
    return OPENTLV_OK;
}

/*
 * Add a newly linked subtree's encoded size to every ancestor and to the
 * document, and count its nodes. The caller has checked the limits, so no sum
 * overflows.
 */
static inline void opentlv_document_node_count(opentlv_document_t *document,
                                               opentlv_document_node_t *node, size_t nodes)
{
    const size_t size = opentlv_document_node_encoded_size(document, node);
    for (opentlv_document_node_t *ancestor = node->parent; ancestor; ancestor = ancestor->parent) {
        ancestor->value_size += size;
    }
    document->size += size;
    document->nodes += nodes;
}

/*
 * Link a detached subtree as the last child of parent, or as the last root
 * when parent is null, and count its nodes.
 */
static inline void opentlv_document_node_append(opentlv_document_t *document,
                                                opentlv_document_node_t *parent,
                                                opentlv_document_node_t *node, size_t nodes)
{
    opentlv_document_node_t **first = parent ? &parent->first_child : &document->first;
    opentlv_document_node_t **last = parent ? &parent->last_child : &document->last;
    node->parent = parent;
    node->prev = *last;
    node->next = NULL;
    if (*last) {
        (*last)->next = node;
    } else {
        *first = node;
    }
    *last = node;
    opentlv_document_node_count(document, node, nodes);
}

/*
 * Link a detached subtree into parent, or among the roots when parent is
 * null, before before, or last when before is null, and count its nodes.
 * The caller has checked the parent and the position.
 */
static inline void opentlv_document_node_link(opentlv_document_t *document,
                                              opentlv_document_node_t *parent,
                                              opentlv_document_node_t *before,
                                              opentlv_document_node_t *node, size_t nodes)
{
    if (!before) {
        opentlv_document_node_append(document, parent, node, nodes);
        return;
    }
    opentlv_document_node_t **first = parent ? &parent->first_child : &document->first;
    node->parent = parent;
    node->prev = before->prev;
    node->next = before;
    if (before->prev) {
        before->prev->next = node;
    } else {
        *first = node;
    }
    before->prev = node;
    opentlv_document_node_count(document, node, nodes);
}

/*
 * Unlink node from its parent, or from the roots, and from its siblings.
 * Subtract the subtree's encoded size from every ancestor and from the
 * document. The node count is left to the caller, which learns it from
 * opentlv_document_release_subtree. node keeps its parent link and its descendants.
 */
static inline void opentlv_document_node_unlink(opentlv_document_t *document,
                                                opentlv_document_node_t *node)
{
    opentlv_document_node_t *parent = node->parent;
    opentlv_document_node_t **first = parent ? &parent->first_child : &document->first;
    opentlv_document_node_t **last = parent ? &parent->last_child : &document->last;
    const size_t size = opentlv_document_node_encoded_size(document, node);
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
    for (opentlv_document_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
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
static inline size_t opentlv_document_release_subtree(opentlv_document_t *document,
                                                      opentlv_document_node_t *node)
{
    opentlv_document_node_t *current = node;
    size_t released = 0;
    for (;;) {
        while (current->first_child) {
            current = current->first_child;
        }
        opentlv_document_node_t *parent = current->parent;
        const int done = current == node;
        if (!done) {
            /* parent is inside the subtree and released later in this call.
             * Released children are dropped, so current is its first child. */
            parent->first_child = current->next;
        }
        opentlv_document_release(document, current,
                                 opentlv_document_node_block_size(document, current));
        ++released;
        if (done) {
            return released;
        }
        current = parent;
    }
}

/* Commit a prepared replacement in the old subtree's position. */
static inline void opentlv_document_node_replace(opentlv_document_t *document,
                                                 opentlv_document_node_t *target,
                                                 opentlv_document_node_t *node, size_t nodes)
{
    opentlv_document_node_t *parent = target->parent;
    opentlv_document_node_t *before = target->next;
    opentlv_document_node_unlink(document, target);
    document->nodes -= opentlv_document_release_subtree(document, target);
    opentlv_document_node_link(document, parent, before, node, nodes);
}

#endif /* OPENTLV_DOCUMENT_INTERNAL_STORAGE_H */
