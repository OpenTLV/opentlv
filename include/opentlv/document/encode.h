// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_ENCODE_H
#define OPENTLV_DOCUMENT_ENCODE_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/core/result.h"
#include "opentlv/core/structure.h"
#include "opentlv/document/document.h"
#include "opentlv/document/export.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief Measure and encode a document, or one node and its descendants,
 * as Fixed TLV.
 * @ingroup document
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Store the size of the encoding of node and its descendants, or of
 * every root when node is null, in the destination format.
 *
 * The format must have the document's tag width. Its length field may have
 * another width or byte order. Measuring in the document's header width
 * takes constant time. Another width may count the nodes it encodes,
 * without recursion. The call never allocates, classifies or changes the
 * document.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG for a node of
 * another document or an invalid format, OPENTLV_ERR_OVERFLOW for a header
 * wider than SIZE_MAX, OPENTLV_ERR_INVALID_TAG_SIZE for another tag width,
 * OPENTLV_ERR_INVALID_LENGTH for a value that the length field cannot hold, or
 * OPENTLV_ERR_OVERFLOW for an encoding longer than SIZE_MAX. On failure *size
 * is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_measure(const opentlv_document_t *document, const opentlv_document_node_t *node,
                         const opentlv_fixed_format_t *format, size_t *size);

/**
 * @brief Encode node and its descendants, or every root when node is null,
 * into data[0..capacity) in the destination format.
 *
 * A Tree Writer writes the nodes' depth-first events with the caller's
 * workspace of frame_capacity frames, one for each open constructed node.
 * It classifies each node by its stored kind and never calls the
 * document's classifier. The call checks the format, lengths, capacity and
 * workspace before it writes a byte. data may be null when capacity is
 * zero, and frames may be null when frame_capacity is zero.
 * @pre The output, the workspace and the document's storage must not
 * overlap.
 * @return OPENTLV_OK with *written set to the encoded size, the results of
 * opentlv_document_measure(), OPENTLV_ERR_BUFFER_TOO_SHORT with *written set to
 * the required size, or OPENTLV_ERR_DEPTH for too few frames. On failure every
 * output byte is unchanged, and other failures preserve *written. The
 * workspace contents are unspecified afterwards.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_encode(const opentlv_document_t *document, const opentlv_document_node_t *node,
                        const opentlv_fixed_format_t *format, uint8_t *data, size_t capacity,
                        opentlv_frame_t *frames, size_t frame_capacity, size_t *written);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_ENCODE_H */
