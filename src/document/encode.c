// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/encode.h"
#include "opentlv/io/writer/tree_writer.h"
#include "internal/storage.h"

/*
 * Measuring and encoding only read the tree. Encoding passes each node's
 * depth-first events to a Tree Writer, which frames the output. Its
 * classifier reports the kind stored in the node, so the document's
 * classifier is never called and cannot disagree with the stored tree.
 */

/*
 * A depth-first pass over the encoded nodes. A pass without a writer only
 * checks that every constructed node finds one of limit frames, so that a
 * later pass with the writer cannot fail.
 */
typedef struct walk {
    tlv_tree_writer_t *writer; /* Null for a pass that writes nothing. */
    size_t limit;              /* Frames for open constructed nodes. */
    size_t depth;              /* Open constructed nodes. */
    tlv_kind_t kind;           /* The stored kind of the node being written. */
} walk_t;

/* The writer's classifier: the kind stored with the node being written. */
static tlv_result_t stored_kind(void *context, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    (void)tag;
    *kind = *(const tlv_kind_t *)context;
    return TLV_OK;
}

static tlv_event_kind_t opening(const tlv_node_t *node)
{
    return node->kind == TLV_KIND_CONSTRUCTED ? TLV_EVENT_BEGIN : TLV_EVENT_ELEMENT;
}

/* Claim or release a frame for one event and write it, if the pass writes. */
static tlv_result_t visit(walk_t *walk, const tlv_document_t *document, const tlv_node_t *node,
                          tlv_event_kind_t kind)
{
    if (kind == TLV_EVENT_BEGIN) {
        if (walk->depth == walk->limit) {
            return TLV_ERR_DEPTH;
        }
        ++walk->depth;
    } else if (kind == TLV_EVENT_END) {
        --walk->depth;
    }
    if (!walk->writer) {
        return TLV_OK;
    }
    /* The writer reads the tag of a BEGIN and ignores the element of an END. */
    tlv_event_t event = {kind, 0, 0, {{NULL, 0}, {NULL, 0}}};
    const size_t tag_size = document->format.identifier.size;
    event.element.tag.data = node_bytes(node);
    event.element.tag.size = tag_size;
    if (kind == TLV_EVENT_ELEMENT) {
        event.element.value.data = node_bytes(node) + tag_size;
        event.element.value.size = node->value_size;
    }
    walk->kind = node->kind;
    return tlv_tree_writer_write(walk->writer, &event);
}

/* Visit the events of root and its descendants without recursion. */
static tlv_result_t walk_subtree(walk_t *walk, const tlv_document_t *document,
                                 const tlv_node_t *root)
{
    const tlv_node_t *node = root;
    tlv_event_kind_t kind = opening(root);
    tlv_result_t result = TLV_OK;
    while (result == TLV_OK && node) {
        result = visit(walk, document, node, kind);
        if (kind == TLV_EVENT_BEGIN && node->first_child) {
            node = node->first_child;
            kind = opening(node);
        } else if (kind == TLV_EVENT_BEGIN) {
            /* An empty constructed node closes at once. */
            kind = TLV_EVENT_END;
        } else if (node == root) {
            node = NULL;
        } else if (node->next) {
            node = node->next;
            kind = opening(node);
        } else {
            node = node->parent;
            kind = TLV_EVENT_END;
        }
    }
    return result;
}

/*
 * Visit root, then each following root when all is set, unless an earlier
 * step has failed. A failed depth pass therefore skips the writing pass.
 */
static tlv_result_t walk_roots(walk_t *walk, const tlv_document_t *document, const tlv_node_t *root,
                               int all, tlv_result_t result)
{
    while (result == TLV_OK && root) {
        result = walk_subtree(walk, document, root);
        root = all ? root->next : NULL;
    }
    return result;
}

/*
 * Measure node's subtree, or every root when node is null, in format.
 * Every node contributes one header, so a header wider or narrower by d
 * bytes changes an encoding by d bytes per node.
 */
static tlv_result_t measure(const tlv_document_t *document, const tlv_node_t *node,
                            const tlv_fixed_format_t *format, size_t *size)
{
    size_t header;
    const tlv_result_t result = tlv_fixed_header_size(format, &header);
    if (result != TLV_OK) {
        return result;
    }
    if (format->identifier.size != document->format.identifier.size) {
        return TLV_ERR_INVALID_TAG_SIZE;
    }
    const size_t stored = node ? node_encoded_size(document, node) : document->size;
    if (header >= document->header_size) {
        /*
         * Each descendant takes at least 1 + n bytes of a value whose
         * length field has n bytes, and a field of m > n bytes adds m - n
         * of them. A value therefore grows by at most (1 + m) / (1 + n),
         * or 4.5 times, while the field's limit grows at least 256 times.
         * Every value still fits, and only the total can exceed SIZE_MAX.
         */
        const size_t growth = header - document->header_size;
        if (growth != 0) {
            const size_t nodes = node ? subtree_nodes(node) : document->nodes;
            if (nodes > (SIZE_MAX - stored) / growth) {
                return TLV_ERR_OVERFLOW;
            }
            *size = stored + nodes * growth;
            return TLV_OK;
        }
        *size = stored;
        return TLV_OK;
    }
    /*
     * A narrower length field shrinks every encoding, so nothing overflows.
     * All lengths share the field, and a root's value contains every value
     * below it, so checking each root's value covers its descendants.
     */
    const size_t shrink = document->header_size - header;
    const tlv_size_t limit = TLV_SIZE_MAX >> (8 * (8 - format->length.size));
    size_t total = 0;
    const tlv_node_t *root = node ? node : document->first;
    while (root) {
        const size_t encoded = node_encoded_size(document, root) - subtree_nodes(root) * shrink;
        if (encoded - header > limit) {
            return TLV_ERR_INVALID_LENGTH;
        }
        total += encoded;
        root = node ? NULL : root->next;
    }
    *size = total;
    return TLV_OK;
}

tlv_result_t tlv_document_measure(const tlv_document_t *document, const tlv_node_t *node,
                                  const tlv_fixed_format_t *format, size_t *size)
{
    if (!document || !format || !size) {
        return TLV_ERR_NULL_ARG;
    }
    if (node_foreign(document, node)) {
        return TLV_ERR_INVALID_ARG;
    }
    size_t measured;
    const tlv_result_t result = measure(document, node, format, &measured);
    if (result == TLV_OK) {
        *size = measured;
    }
    return result;
}

tlv_result_t tlv_document_encode(const tlv_document_t *document, const tlv_node_t *node,
                                 const tlv_fixed_format_t *format, uint8_t *data, size_t capacity,
                                 tlv_frame_t *frames, size_t frame_capacity, size_t *written)
{
    if (!document || !format || !written || (!data && capacity != 0) ||
        (!frames && frame_capacity != 0)) {
        return TLV_ERR_NULL_ARG;
    }
    if (node_foreign(document, node)) {
        return TLV_ERR_INVALID_ARG;
    }
    size_t size;
    tlv_result_t result = measure(document, node, format, &size);
    if (result != TLV_OK) {
        return result;
    }
    if (size > capacity) {
        *written = size;
        return TLV_ERR_BUFFER_TOO_SHORT;
    }

    const tlv_node_t *root = node ? node : document->first;
    const int all = !node;
    walk_t walk = {NULL, frame_capacity, 0, TLV_KIND_PRIMITIVE};
    const tlv_classifier_t classifier = {stored_kind, &walk.kind};
    tlv_tree_writer_t writer;
    /* Every argument that initialization checks has been validated. */
    result =
        tlv_tree_writer_init(&writer, data, capacity, format, &classifier, frames, frame_capacity);
    /* Every constructed node lies below max_depth, so only a smaller
     * workspace needs a pass that finds the depth before writing. */
    if (frame_capacity < document->max_depth) {
        result = walk_roots(&walk, document, root, all, result);
    }
    /* The checks above leave the writer nothing to reject. */
    walk.writer = &writer;
    result = walk_roots(&walk, document, root, all, result);
    if (result == TLV_OK) {
        *written = writer.pos;
    }
    return result;
}
