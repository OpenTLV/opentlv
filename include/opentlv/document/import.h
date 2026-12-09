// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_IMPORT_H
#define OPENTLV_DOCUMENT_IMPORT_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/result.h"
#include "opentlv/core/structure.h"
#include "opentlv/document/document.h"
#include "opentlv/document/export.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief Build or edit an owned document from complete Fixed TLV input or
 * build one from structural events.
 * @ingroup document
 */

/** An unfinished document and the open node that the next event extends.
 * Create with tlv_document_builder_create() and release with
 * tlv_document_builder_destroy(). The layout is private.
 */
typedef struct tlv_document_builder tlv_document_builder_t;

/**
 * The bytes that an imported node's element occupied in the input of the
 * call that imported it. A zero size means that the node has no location.
 */
typedef struct tlv_source_location {
    size_t offset; /**< First tag byte, relative to the start of that input. */
    size_t size;   /**< Header and declared value bytes. */
} tlv_source_location_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Read complete Fixed TLV input into a new document.
 *
 * The input holds zero or more complete roots in options->format. A Tree
 * Reader frames and classifies each element with the options' classifier and
 * the caller's workspace of capacity frames. Each element becomes a node, in
 * wire order. The document copies every tag and primitive payload, so the
 * input and the workspace need only last for the call. Source locations,
 * when recorded, are relative to data. data may be null when size is zero,
 * and frames may be null when capacity is zero.
 * @pre The workspace must not overlap the input.
 * @return TLV_OK, a result of tlv_document_create(), TLV_ERR_TRUNCATED,
 * TLV_ERR_NESTING, a classifier error, TLV_ERR_INVALID_ARG for an invalid
 * classification, TLV_ERR_DEPTH, TLV_ERR_LIMIT or TLV_ERR_ALLOCATION. On
 * failure *document is unchanged and the call has released every block it
 * allocated.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_parse(const tlv_document_options_t *options, const uint8_t *data, size_t size,
                   tlv_frame_t *frames, size_t capacity, tlv_document_t **document);

/**
 * @brief Insert a constructed node and the children encoded in its value.
 *
 * A null parent selects the roots and a null before appends. The tag must
 * classify as constructed. The value holds zero or more complete Fixed TLV
 * elements in the document's format. The supplied frames are scratch space
 * for constructed descendants of the new node. The document's depth limit
 * also counts the new node and its ancestors. Source locations, when
 * recorded, are relative to the element's encoding: the new node lies at
 * offset 0 and its children follow its header. frames may be null when
 * capacity is zero. node may be null when the handle is not needed.
 * @pre The workspace must not overlap input or document storage. Input may
 * borrow the document's tag or primitive value bytes.
 * @return TLV_OK, a result of tlv_document_insert(), TLV_ERR_TRUNCATED for
 * an incomplete direct child or TLV_ERR_NESTING for a child that exceeds
 * a nested element's bounds. Success increments the revision once and
 * preserves existing handles and views. On failure the document, its
 * handles and views, and *node are unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_insert_constructed(
    tlv_document_t *document, const tlv_node_t *parent, const tlv_node_t *before,
    const tlv_element_t *element, tlv_frame_t *frames, size_t capacity, const tlv_node_t **node);

/**
 * @brief Replace node and its descendants with a constructed node and the
 * children encoded in its value.
 *
 * The replacement takes node's position. Input and workspace follow
 * tlv_document_insert_constructed(). Limits are checked as if the entire
 * old subtree had been removed. The call copies all input it needs before
 * releasing that subtree, so element may borrow its bytes. replacement may
 * be null when the handle is not needed.
 * @return The results of tlv_document_insert_constructed(). Success
 * increments the revision once and invalidates only the removed subtree's
 * handles and views. On failure the document, its handles and views, and
 * *replacement are unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_replace_constructed(
    tlv_document_t *document, const tlv_node_t *node, const tlv_element_t *element,
    tlv_frame_t *frames, size_t capacity, const tlv_node_t **replacement);

/**
 * @brief Insert one selected Fixed TLV element, including its descendants.
 *
 * A null parent selects the roots and a null before appends. The caller
 * supplies the exact encoded span of a primitive or constructed element.
 * The Tree Reader uses the document's format and classifier. The scratch
 * workspace counts constructed levels from the selected root, including
 * that root when constructed. The document's depth limit includes the
 * destination ancestors. Source locations, when recorded, are relative to
 * data, so the selected element lies at offset 0. frames may be null when
 * capacity is zero. node may be null when the handle is not needed.
 * @pre The workspace must not overlap input or document storage. Input may
 * borrow the document's tag or primitive value bytes.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG for an empty span,
 * trailing bytes, an invalid position or classification, TLV_ERR_TRUNCATED,
 * TLV_ERR_NESTING, a classifier error, TLV_ERR_DEPTH, TLV_ERR_INVALID_LENGTH,
 * TLV_ERR_OVERFLOW, TLV_ERR_LIMIT or TLV_ERR_ALLOCATION. Success increments
 * the revision once and preserves existing handles and views. On failure
 * the document, its handles and views, and *node are unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_insert_subtree(tlv_document_t *document, const tlv_node_t *parent,
                            const tlv_node_t *before, const uint8_t *data, size_t size,
                            tlv_frame_t *frames, size_t capacity, const tlv_node_t **node);

/**
 * @brief Validate and copy the options and create a builder that holds an
 * empty, unfinished document.
 *
 * Creation checks the options as tlv_document_create() does and allocates
 * with the selected allocator. It does not call the classifier.
 * @return The results of tlv_document_create(). On failure *builder is
 * unchanged and nothing remains allocated.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_builder_create(
    const tlv_document_options_t *options, tlv_document_builder_t **builder);

/**
 * @brief Release the builder and the document it has not published.
 *
 * A null builder is ignored. A document published by
 * tlv_document_builder_finish() belongs to the caller and is not affected.
 * Destruction never calls the classifier, never fails and does not recurse.
 */
OPENTLV_DOCUMENT_API void tlv_document_builder_destroy(tlv_document_builder_t *builder);

/**
 * @brief Add one structural event to the unfinished document.
 *
 * A BEGIN appends an empty constructed node to the innermost open node, or
 * as a root, and opens it. An ELEMENT appends a primitive node there. An END
 * closes the innermost open node. Like a Tree Writer, the builder ignores
 * the depth, a BEGIN value and the element of an END. It ignores the offset
 * and a BEGIN's value size too, unless the document records source
 * locations: a BEGIN or ELEMENT then records offset as the node's location,
 * which spans the header and the value size. The event and its bytes need
 * only last for the call.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG,
 * TLV_ERR_INVALID_TAG_SIZE, TLV_ERR_NATIVE_SIZE, TLV_ERR_INVALID_LENGTH,
 * TLV_ERR_OVERFLOW, also for a location that ends past SIZE_MAX, a
 * classifier error, TLV_ERR_DEPTH, TLV_ERR_LIMIT or
 * TLV_ERR_ALLOCATION. On failure the builder and its unfinished document are
 * unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_builder_add(tlv_document_builder_t *builder, const tlv_event_t *event);

/**
 * @brief Publish the document once every opened node has been closed.
 *
 * On success *document receives the document, which the caller owns and
 * releases with tlv_document_destroy(). The builder then holds no document.
 * Later adds and finishes return TLV_ERR_INVALID_ARG, and the builder must
 * still be destroyed.
 * @return TLV_OK, TLV_ERR_NULL_ARG, or TLV_ERR_INVALID_ARG while a node is
 * open or after a successful finish. On failure the builder and *document
 * are unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t
tlv_document_builder_finish(tlv_document_builder_t *builder, tlv_document_t **document);

/**
 * @brief Store where node's element lay in the input that imported it.
 *
 * A document created with TLV_DOCUMENT_SOURCE_LOCATIONS records the
 * location of each node that a parse, a builder event or a wire-backed edit
 * creates. Later edits never change a recorded location. A node inserted
 * from an element, and every node of a document without the flag, has no
 * location: the call stores a zero offset and size.
 * @return TLV_OK, TLV_ERR_NULL_ARG or TLV_ERR_INVALID_ARG for a node of
 * another document. On failure *location is unchanged.
 */
TLV_NODISCARD OPENTLV_DOCUMENT_API tlv_result_t tlv_document_source_location(
    const tlv_document_t *document, const tlv_node_t *node, tlv_source_location_t *location);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_IMPORT_H */
