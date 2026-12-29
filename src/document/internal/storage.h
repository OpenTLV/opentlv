// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_INTERNAL_STORAGE_H
#define OPENTLV_DOCUMENT_INTERNAL_STORAGE_H

#include "opentlv/document/document.h"
#include "opentlv/document/import.h"
#include "opentlv/core/value.h"
#include <string.h>

/* The writer's classifier: the kind stored with the node being written. */
static inline opentlv_result_t opentlv_document_stored_kind(void *context, const opentlv_tag_t *tag,
                                                            opentlv_kind_t *kind)
{
    (void)tag;
    *kind = *(const opentlv_kind_t *)context;
    return OPENTLV_OK;
}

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
    size_t tag_size;
    size_t framing_size; /* Home prefix and trailer, excluding the value. */
    opentlv_kind_t kind;
    opentlv_form_t form;
};

struct opentlv_document {
    opentlv_format_t home;
    opentlv_classifier_t classifier;
    opentlv_allocator_t allocator; /* Copied, so the caller's record may expire. */
    size_t max_depth;
    size_t max_nodes;
    size_t max_size;
    size_t header_size;             /* Fixed adapter fast path, zero for custom formats. */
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
    size_t depth;                  /* Open generic containers awaiting final measurement. */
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
opentlv_document_node_encoded_size(const opentlv_document_node_t *node)
{
    return node->framing_size + node->value_size;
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
opentlv_document_node_bytes_size(const opentlv_document_node_t *node)
{
    const size_t payload = node->kind == OPENTLV_KIND_PRIMITIVE ? node->value_size : 0;
    return node->tag_size + payload;
}

/* The size requested for the node's block. opentlv_document_node_create checked that it fits. */
OPENTLV_NODISCARD static inline size_t
opentlv_document_node_block_size(const opentlv_document_t *document,
                                 const opentlv_document_node_t *node)
{
    return sizeof(opentlv_document_node_t) + opentlv_document_node_bytes_size(node) +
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
               opentlv_document_node_bytes(node) + opentlv_document_node_bytes_size(node),
               sizeof location);
    }
    return location;
}

/*
 * Allocate an unlinked node holding copies of element's tag and, for a
 * primitive, its payload. The caller supplies a readable nonempty tag and
 * a native primitive payload extent. A
 * constructed node copies no value. element may borrow another node's bytes.
 * A document that records locations stores location, which is zero for a
 * node without one. On failure nothing is allocated and *node is unchanged.
 */
OPENTLV_NODISCARD static inline opentlv_result_t
opentlv_document_node_create(opentlv_document_t *document, const opentlv_element_t *element,
                             opentlv_kind_t kind, size_t extent,
                             const opentlv_document_source_location_t *location,
                             opentlv_document_node_t **node)
{
    const size_t tag_size = element->tag.size;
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
    created->form = OPENTLV_FORM_DEFINITE;
    created->tag_size = tag_size;
    created->framing_size = extent - payload;
    *node = created;
    return OPENTLV_OK;
}

/* Core checks the logical sum. Narrow only the complete extent. */
OPENTLV_NODISCARD static inline opentlv_result_t
opentlv_document_extent(const opentlv_format_t *format, const opentlv_tag_t *tag,
                        opentlv_size_t value, opentlv_kind_t kind, opentlv_form_t form,
                        size_t *extent)
{
    opentlv_measurement_t sizes;
    const opentlv_result_t result =
        opentlv_format_measure_form(format, tag, value, &kind, &form, &sizes);
    if (result != OPENTLV_OK) {
        return result;
    }
    const opentlv_size_t total = sizes.prefix + value + sizes.trailer;
    return opentlv_size_to_native(total, extent);
}

OPENTLV_NODISCARD static inline opentlv_result_t
opentlv_document_classify(const opentlv_document_t *document, const opentlv_tag_t *tag,
                          opentlv_kind_t *kind)
{
    if (!tag->data && tag->size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!tag->size) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    if (document->classifier.classify) {
        const opentlv_result_t result =
            opentlv_classifier_classify(&document->classifier, tag, kind);
        if (result != OPENTLV_OK ||
            !(document->home.capabilities & OPENTLV_FORMAT_CAPABILITY_CLASSIFY)) {
            return result;
        }
        opentlv_kind_t intrinsic;
        const opentlv_result_t classified =
            opentlv_format_classify(&document->home, tag, &intrinsic);
        if (classified != OPENTLV_OK) {
            return classified;
        }
        return intrinsic == *kind ? OPENTLV_OK : OPENTLV_ERR_INVALID_ARG;
    }
    return opentlv_format_classify(&document->home, tag, kind);
}

/* Propagate the replacement as one change, even if removing the old child
 * alone would give an unrepresentable intermediate parent. Commit repeats
 * the preflight with the format's immutable, deterministic measurement. */
static inline opentlv_result_t opentlv_document_resize(opentlv_document_t *document,
                                                       opentlv_document_node_t *parent,
                                                       size_t added, size_t removed, int commit)
{
    if (document->header_size && parent) {
        /* Every ancestor has the same header width. The outermost has the
         * largest value, and Fixed reports a wire length error before native
         * overflow. On commit the preflighted delta applies at every level. */
        if (commit) {
            for (; parent; parent = parent->parent) {
                parent->value_size = parent->value_size - removed + added;
            }
        } else {
            while (parent->parent) {
                parent = parent->parent;
            }
            const size_t retained = parent->value_size - removed;
            const opentlv_size_t limit =
                OPENTLV_SIZE_MAX >> (8 * (8 - document->home.fixed.length.size));
            if (added > limit || retained > limit - added) {
                return OPENTLV_ERR_INVALID_LENGTH;
            }
            if (added > SIZE_MAX - document->header_size - retained) {
                return OPENTLV_ERR_OVERFLOW;
            }
        }
    } else {
        for (; parent; parent = parent->parent) {
            const size_t retained = parent->value_size - removed;
            if (added > SIZE_MAX - retained) {
                return OPENTLV_ERR_OVERFLOW;
            }
            const size_t value = retained + added;
            const opentlv_tag_t tag = {opentlv_document_node_bytes(parent), parent->tag_size};
            size_t extent;
            const opentlv_result_t result = opentlv_document_extent(
                &document->home, &tag, value, parent->kind, parent->form, &extent);
            if (result != OPENTLV_OK) {
                return result;
            }
            removed = opentlv_document_node_encoded_size(parent);
            added = extent;
            if (commit) {
                parent->value_size = value;
                parent->framing_size = extent - value;
            }
        }
    }
    const size_t retained = document->size - removed;
    if (added > document->max_size - retained) {
        return OPENTLV_ERR_LIMIT;
    }
    if (commit) {
        document->size = retained + added;
    }
    return OPENTLV_OK;
}

OPENTLV_NODISCARD static inline opentlv_result_t
opentlv_document_check_limits(opentlv_document_t *document, const opentlv_document_node_t *parent,
                              opentlv_kind_t kind, size_t added, size_t removed, size_t nodes)
{
    if (kind == OPENTLV_KIND_CONSTRUCTED) {
        size_t depth = 0;
        for (const opentlv_document_node_t *p = parent; p; p = p->parent) {
            ++depth;
        }
        if (depth >= document->max_depth) {
            return OPENTLV_ERR_DEPTH;
        }
    }
    const opentlv_result_t result =
        opentlv_document_resize(document, (opentlv_document_node_t *)parent, added, removed, 0);
    if (result != OPENTLV_OK) {
        return result;
    }
    return nodes >= document->max_nodes ? OPENTLV_ERR_LIMIT : OPENTLV_OK;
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
    document->nodes += nodes;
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
    document->nodes += nodes;
}

/*
 * Unlink node from its parent, or from the roots, and from its siblings.
 * Accounting is committed separately. The caller learns the node count from
 * opentlv_document_release_subtree. node keeps its parent link and its descendants.
 */
static inline void opentlv_document_node_unlink(opentlv_document_t *document,
                                                opentlv_document_node_t *node)
{
    opentlv_document_node_t *parent = node->parent;
    opentlv_document_node_t **first = parent ? &parent->first_child : &document->first;
    opentlv_document_node_t **last = parent ? &parent->last_child : &document->last;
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
