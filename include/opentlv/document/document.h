// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_DOCUMENT_H
#define OPENTLV_DOCUMENT_DOCUMENT_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/element.h"
#include "opentlv/core/format.h"
#include "opentlv/core/result.h"
#include "opentlv/core/structure.h"
#include "opentlv/document/export.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief An owned, mutable tree of TLV nodes with caller-selected
 * allocation, limits and tag classification.
 * @ingroup document
 */

/** An owned tree of nodes. Create with opentlv_document_create() and release
 * with opentlv_document_destroy(). The layout is private.
 */
typedef struct opentlv_document opentlv_document_t;

/**
 * A node owned by a document. A handle identifies the same node from its
 * insertion until the node, or one of its ancestors, is erased or replaced,
 * or the document is destroyed. Other operations never move a node.
 */
typedef struct opentlv_document_node opentlv_document_node_t;

/**
 * Return a block of at least size bytes, aligned like a block from malloc,
 * or null on failure. size is never zero.
 */
typedef void *(*opentlv_allocator_allocate_fn_t)(void *context, size_t size);

/** Release a block returned by the same allocator, with its requested size. */
typedef void (*opentlv_allocator_release_fn_t)(void *context, void *block, size_t size);

/** Caller-supplied storage for a document. The document copies this record. */
typedef struct opentlv_allocator {
    opentlv_allocator_allocate_fn_t allocate; /**< Required callback. */
    opentlv_allocator_release_fn_t release;   /**< Required callback. */
    void *context; /**< Passed unchanged to both callbacks. May be null. */
} opentlv_allocator_t;

/** Bits of opentlv_document_options_t::flags. */
typedef enum opentlv_document_flag {
    /** Record where each node imported from wire input lies in that input. */
    OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS = 1
} opentlv_document_flag_t;

/** Settings copied by opentlv_document_create(). Every member must be set. */
typedef struct opentlv_document_options {
    opentlv_fixed_format_t format;   /**< Tag width and the length field every node must fit. */
    opentlv_classifier_t classifier; /**< Decides whether each inserted tag is constructed. */
    const opentlv_allocator_t *allocator; /**< Null selects malloc and free. */
    size_t max_depth;                     /**< Frames a Tree Reader needs: constructed nesting. */
    size_t max_nodes;                     /**< Most live nodes. */
    size_t max_size;                      /**< Most bytes in the document's encoding. */
    uint32_t flags;                       /**< Zero or OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS. */
} opentlv_document_options_t;

/** Generic home format and owned tree limits. */
typedef struct opentlv_document_format_options {
    opentlv_format_t format; /**< Home format. Custom ops and context must outlive the tree. */
    opentlv_classifier_t classifier;      /**< Optional when the format classifies identifiers. */
    const opentlv_allocator_t *allocator; /**< Null selects malloc and free. */
    size_t max_depth;                     /**< Frames a Tree Reader needs: constructed nesting. */
    size_t max_nodes;                     /**< Most live nodes. */
    size_t max_size;                      /**< Most bytes in the document's encoding. */
    uint32_t flags;                       /**< Zero or OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS. */
} opentlv_document_format_options_t;

#ifdef __cplusplus
extern "C" {
#endif

/** Create an empty document. The format must support measurement and the
 * format or classifier must resolve node kinds. All outputs publish on success.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_create_format(
    const opentlv_document_format_options_t *options, opentlv_document_t **document);

/**
 * @brief Validate and copy the options and create an empty document.
 *
 * The document allocates its own record with the selected allocator. The
 * classifier context and the allocator context must stay valid until the
 * document is destroyed. Creation does not call the classifier.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG for an invalid
 * format or an unknown flag, OPENTLV_ERR_OVERFLOW or OPENTLV_ERR_ALLOCATION. On
 * failure *document is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_create(const opentlv_document_options_t *options, opentlv_document_t **document);

/**
 * @brief Release every node and the document with the document's allocator.
 *
 * A null document is ignored. Every handle and view of the document becomes
 * invalid. Destruction never calls the classifier and does not recurse.
 */
OPENTLV_DOCUMENT_API void opentlv_document_destroy(opentlv_document_t *document);

/**
 * @brief Read the number of successful mutations since creation, modulo 2^64.
 * @return OPENTLV_OK or OPENTLV_ERR_NULL_ARG. On failure *revision is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_revision(const opentlv_document_t *document, uint64_t *revision);

/**
 * @brief Store the first child of parent, or the first root when parent is
 * null. Store null when there is none, including for a primitive parent.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG for a parent of
 * another document. On failure *child is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_first_child(
    const opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t **child);

/** @brief Like opentlv_document_first_child(), for the last child or root. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_last_child(
    const opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t **child);

/**
 * @brief Store the node after node among its siblings, or null after the last.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG for a node of
 * another document. On failure *sibling is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_next_sibling(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_document_node_t **sibling);

/** @brief Like opentlv_document_next_sibling(), for the node before node. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_prev_sibling(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_document_node_t **sibling);

/**
 * @brief Store the constructed node that contains node, or null for a root.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG for a node of
 * another document. On failure *parent is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_parent(const opentlv_document_t *document, const opentlv_document_node_t *node,
                        const opentlv_document_node_t **parent);

/**
 * @brief Store the kind that the classifier assigned when node was inserted.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG. On failure *kind
 * is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_kind(
    const opentlv_document_t *document, const opentlv_document_node_t *node, opentlv_kind_t *kind);

/**
 * @brief Store views of node's owned tag and, for a primitive, its payload.
 *
 * A constructed node has an empty value with a null pointer. The views stay
 * valid until node is invalidated, even across other mutations.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG. On failure
 * *element is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_element(const opentlv_document_t *document, const opentlv_document_node_t *node,
                         opentlv_element_t *element);

/**
 * @brief Find the first child of parent, or root when parent is null, that
 * follows after and has the given tag bytes. Store null when none matches.
 *
 * A null after starts with the first child. Only direct children are
 * searched, in order, so repeating the call with the previous match as after
 * visits every duplicate.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG for a handle of
 * another document or an after that is not a child of parent, or
 * OPENTLV_ERR_INVALID_TAG_SIZE. On failure *match is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_find_child(
    const opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *after, const opentlv_tag_t *tag,
    const opentlv_document_node_t **match);

/**
 * @brief Copy element into a new node before the child before of parent.
 *
 * A null parent inserts a root. A null before appends. The classifier
 * decides the kind. A constructed node starts with no children and requires
 * an empty value. node may be null when the handle is not needed.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG,
 * OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_ERR_NATIVE_SIZE, OPENTLV_ERR_INVALID_LENGTH,
 * OPENTLV_ERR_OVERFLOW, a classifier error, OPENTLV_ERR_DEPTH, OPENTLV_ERR_LIMIT or
 * OPENTLV_ERR_ALLOCATION. On failure the document and *node are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_insert(opentlv_document_t *document, const opentlv_document_node_t *parent,
                        const opentlv_document_node_t *before, const opentlv_element_t *element,
                        const opentlv_document_node_t **node);

/**
 * @brief Remove node and its descendants and release their storage.
 *
 * Erasing remeasures affected ancestors before releasing any nodes. A custom
 * format may reject their new values. The application classifier is never called.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG. On failure the
 * document is unchanged. Format measurement errors also propagate.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_erase(opentlv_document_t *document, const opentlv_document_node_t *node);

/**
 * @brief Replace node and its descendants with a new node copied from element.
 *
 * The new node takes node's position. Limits are checked as if node's
 * subtree had already been removed. element may borrow bytes of node.
 * replacement may be null when the handle is not needed.
 * @return The results of opentlv_document_insert(). On failure the document
 * and *replacement are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_replace(
    opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_element_t *element, const opentlv_document_node_t **replacement);

/** Query the stored framing form. A primitive always has definite form. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_node_form(
    const opentlv_document_t *document, const opentlv_document_node_t *node, opentlv_form_t *form);

/** Change form in place after measuring all affected ancestors. Setting the current
 * form succeeds without changing the revision. Failure preserves the entire tree. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_set_form(
    opentlv_document_t *document, const opentlv_document_node_t *node, opentlv_form_t form);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_DOCUMENT_H */
