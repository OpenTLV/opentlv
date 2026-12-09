// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_DOCUMENT_H
#define OPENTLV_DOCUMENT_DOCUMENT_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/element.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/core/result.h"
#include "opentlv/core/structure.h"
#include "opentlv/document/export.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief An owned, mutable tree of Fixed TLV nodes with caller-selected
 * allocation, limits and tag classification.
 * @ingroup document
 */

/** An owned tree of nodes. Create with tlv_document_create() and release
 * with tlv_document_destroy(). The layout is private.
 */
typedef struct tlv_document tlv_document_t;

/**
 * A node owned by a document. A handle identifies the same node from its
 * insertion until the node, or one of its ancestors, is erased or replaced,
 * or the document is destroyed. Other operations never move a node.
 */
typedef struct tlv_node tlv_node_t;

/**
 * Return a block of at least size bytes, aligned like a block from malloc,
 * or null on failure. size is never zero.
 */
typedef void *(*tlv_allocate_fn_t)(void *context, size_t size);

/** Release a block returned by the same allocator, with its requested size. */
typedef void (*tlv_release_fn_t)(void *context, void *block, size_t size);

/** Caller-supplied storage for a document. The document copies this record. */
typedef struct tlv_allocator {
    tlv_allocate_fn_t allocate; /**< Required callback. */
    tlv_release_fn_t release;   /**< Required callback. */
    void *context;              /**< Passed unchanged to both callbacks. May be null. */
} tlv_allocator_t;

/** Bits of tlv_document_options_t::flags. */
typedef enum tlv_document_flag {
    /** Record where each node imported from wire input lies in that input. */
    TLV_DOCUMENT_SOURCE_LOCATIONS = 1
} tlv_document_flag_t;

/** Settings copied by tlv_document_create(). Every member must be set. */
typedef struct tlv_document_options {
    tlv_fixed_format_t format;        /**< Tag width and the length field every node must fit. */
    tlv_classifier_t classifier;      /**< Decides whether each inserted tag is constructed. */
    const tlv_allocator_t *allocator; /**< Null selects malloc and free. */
    size_t max_depth;                 /**< Frames a Tree Reader needs: constructed nesting. */
    size_t max_nodes;                 /**< Most live nodes. */
    size_t max_size;                  /**< Most bytes in the document's encoding. */
    uint32_t flags;                   /**< Zero or TLV_DOCUMENT_SOURCE_LOCATIONS. */
} tlv_document_options_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Validate and copy the options and create an empty document.
 *
 * The document allocates its own record with the selected allocator. The
 * classifier context and the allocator context must stay valid until the
 * document is destroyed. Creation does not call the classifier.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG for an invalid
 * format or an unknown flag, TLV_ERR_OVERFLOW or TLV_ERR_ALLOCATION. On
 * failure *document is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_create(const tlv_document_options_t *options, tlv_document_t **document);

/**
 * @brief Release every node and the document with the document's allocator.
 *
 * A null document is ignored. Every handle and view of the document becomes
 * invalid. Destruction never calls the classifier and does not recurse.
 */
OPENTLV_DOCUMENT_API void tlv_document_destroy(tlv_document_t *document);

/**
 * @brief Read the number of successful mutations since creation, modulo 2^64.
 * @return TLV_OK or TLV_ERR_NULL_ARG. On failure *revision is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_revision(const tlv_document_t *document, uint64_t *revision);

/**
 * @brief Store the first child of parent, or the first root when parent is
 * null. Store null when there is none, including for a primitive parent.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG for a parent of
 * another document. On failure *child is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_first_child(
    const tlv_document_t *document, const tlv_node_t *parent, const tlv_node_t **child);

/** @brief Like tlv_document_first_child(), for the last child or root. */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_last_child(
    const tlv_document_t *document, const tlv_node_t *parent, const tlv_node_t **child);

/**
 * @brief Store the node after node among its siblings, or null after the last.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG for a node of
 * another document. On failure *sibling is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_next_sibling(
    const tlv_document_t *document, const tlv_node_t *node, const tlv_node_t **sibling);

/** @brief Like tlv_document_next_sibling(), for the node before node. */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_prev_sibling(
    const tlv_document_t *document, const tlv_node_t *node, const tlv_node_t **sibling);

/**
 * @brief Store the constructed node that contains node, or null for a root.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG for a node of
 * another document. On failure *parent is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_parent(const tlv_document_t *document,
                                                                    const tlv_node_t *node,
                                                                    const tlv_node_t **parent);

/**
 * @brief Store the kind that the classifier assigned when node was inserted.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG. On failure *kind
 * is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_kind(const tlv_document_t *document,
                                                                  const tlv_node_t *node,
                                                                  tlv_kind_t *kind);

/**
 * @brief Store views of node's owned tag and, for a primitive, its payload.
 *
 * A constructed node has an empty value with a null pointer. The views stay
 * valid until node is invalidated, even across other mutations.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG. On failure
 * *element is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_element(const tlv_document_t *document,
                                                                     const tlv_node_t *node,
                                                                     tlv_element_t *element);

/**
 * @brief Find the first child of parent, or root when parent is null, that
 * follows after and has the given tag bytes. Store null when none matches.
 *
 * A null after starts with the first child. Only direct children are
 * searched, in order, so repeating the call with the previous match as after
 * visits every duplicate.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG for a handle of
 * another document or an after that is not a child of parent, or
 * TLV_ERR_INVALID_TAG_SIZE. On failure *match is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_find_child(const tlv_document_t *document, const tlv_node_t *parent,
                        const tlv_node_t *after, const tlv_tag_t *tag, const tlv_node_t **match);

/**
 * @brief Copy element into a new node before the child before of parent.
 *
 * A null parent inserts a root. A null before appends. The classifier
 * decides the kind. A constructed node starts with no children and requires
 * an empty value. node may be null when the handle is not needed.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG,
 * TLV_ERR_INVALID_TAG_SIZE, TLV_ERR_NATIVE_SIZE, TLV_ERR_INVALID_LENGTH,
 * TLV_ERR_OVERFLOW, a classifier error, TLV_ERR_DEPTH, TLV_ERR_LIMIT or
 * TLV_ERR_ALLOCATION. On failure the document and *node are unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_insert(tlv_document_t *document,
                                                                    const tlv_node_t *parent,
                                                                    const tlv_node_t *before,
                                                                    const tlv_element_t *element,
                                                                    const tlv_node_t **node);

/**
 * @brief Remove node and its descendants and release their storage.
 *
 * Erasing never allocates, calls the classifier or recurses.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG. On failure the
 * document is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_erase(tlv_document_t *document,
                                                                   const tlv_node_t *node);

/**
 * @brief Replace node and its descendants with a new node copied from element.
 *
 * The new node takes node's position. Limits are checked as if node's
 * subtree had already been removed. element may borrow bytes of node.
 * replacement may be null when the handle is not needed.
 * @return The results of tlv_document_insert(). On failure the document
 * and *replacement are unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_replace(tlv_document_t *document, const tlv_node_t *node, const tlv_element_t *element,
                     const tlv_node_t **replacement);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_DOCUMENT_H */
