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
 * @brief Build an owned document from complete Fixed TLV input or from
 * structural events.
 * @ingroup document
 */

/** An unfinished document and the open node that the next event extends.
 * Create with tlv_document_builder_create() and release with
 * tlv_document_builder_destroy(). The layout is private.
 */
typedef struct tlv_document_builder tlv_document_builder_t;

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
 * input and the workspace need only last for the call. data may be null when
 * size is zero, and frames may be null when capacity is zero.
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
 * the depth, the offset, a BEGIN value and the element of an END. The event
 * and its bytes need only last for the call.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG,
 * TLV_ERR_INVALID_TAG_SIZE, TLV_ERR_NATIVE_SIZE, TLV_ERR_INVALID_LENGTH,
 * TLV_ERR_OVERFLOW, a classifier error, TLV_ERR_DEPTH, TLV_ERR_LIMIT or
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

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_IMPORT_H */
