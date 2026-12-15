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
 * in its home format or a representable destination format.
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

/** Scratch counts in typed entries for the selected roots or subtree. */
typedef struct opentlv_document_requirements {
    size_t measure_frames;
    size_t constructed_sizes;
    size_t write_frames;
} opentlv_document_requirements_t;

typedef struct opentlv_document_measure_frame {
    size_t value;
    size_t plan_index;
} opentlv_document_measure_frame_t;

/** Exclusive aligned buffers. All may be null when their capacity is zero.
 * Scratch, document storage and output must be disjoint.
 */
typedef struct opentlv_document_workspace {
    opentlv_document_measure_frame_t *measure_frames;
    size_t measure_capacity;
    size_t *constructed_sizes;
    size_t size_capacity;
    opentlv_write_frame_t *write_frames;
    size_t write_capacity;
} opentlv_document_workspace_t;

/** Null node selects all roots. Null format selects the home encoding. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_requirements(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_format_t *format, opentlv_document_requirements_t *requirements);

/** Measurement uses only measure_frames. A null workspace supplies zero entries. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_measure_format(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_format_t *format, const opentlv_document_workspace_t *workspace, size_t *size);

/** Preflight the complete selection before writing. Short output reports the
 * required byte count. Short workspace returns OPENTLV_ERR_DEPTH. Other failures
 * preserve written. Output atomicity requires a conforming format emitter.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_encode_format(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_format_t *format, const opentlv_document_workspace_t *workspace, uint8_t *data,
    size_t capacity, size_t *written);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_ENCODE_H */
