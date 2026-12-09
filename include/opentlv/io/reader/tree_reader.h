// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_READER_TREE_READER_H
#define OPENTLV_IO_READER_TREE_READER_H

#include "opentlv/core/diagnostic.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/core/structure.h"
#include "opentlv/io/export.h"

/** @file
 * @brief Traverse nested Fixed TLV in a complete, bounded input buffer as
 * structural events.
 * @ingroup io
 */

#ifdef __cplusplus
extern "C" {
#endif

/** A depth-first cursor over borrowed bytes and a caller-owned frame
 * workspace. Initialize with opentlv_tree_reader_init() and treat the fields as
 * read-only. A copy shares the workspace, so use only one copy after the
 * copy is made.
 */
typedef struct opentlv_tree_reader {
    const uint8_t *data;             /**< Start of the caller's input buffer. */
    size_t size;                     /**< Number of readable input bytes. */
    size_t pos;                      /**< Next element, or the end of the innermost open value. */
    opentlv_fixed_format_t format;   /**< Snapshot of the field widths and length byte order. */
    opentlv_classifier_t classifier; /**< Snapshot of the caller's tag policy. */
    opentlv_frame_t *frames;         /**< Caller-owned workspace, one frame per open element. */
    size_t capacity;                 /**< Frames in the workspace, which is the depth limit. */
    size_t depth;                    /**< Open constructed elements. */
} opentlv_tree_reader_t;

/**
 * @brief Validate and copy the format and classifier, borrow the input and
 * workspace, and start at offset zero with no element open.
 *
 * data may be null when size is zero, and frames may be null when capacity is
 * zero. The classifier and its callback are required. Initialization does not
 * inspect any input bytes, call the classifier or touch the workspace. The
 * format and classifier objects may go out of scope after this call, but the
 * classifier's context must stay valid while the cursor is used.
 * @pre The reader object and the workspace must occupy storage disjoint from
 * each other and from the input bytes. Keep the input alive and unchanged
 * while using the reader or any published event.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG or OPENTLV_ERR_OVERFLOW.
 * On failure the previous reader and the workspace are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_tree_reader_init(
    opentlv_tree_reader_t *reader, const uint8_t *data, size_t size,
    const opentlv_fixed_format_t *format, const opentlv_classifier_t *classifier,
    opentlv_frame_t *frames, size_t capacity);

/**
 * @brief Publish the next BEGIN, ELEMENT or END event in depth-first wire order.
 *
 * Each element is framed by opentlv_element_read_with_diagnostic() within the innermost
 * open value, or within the input at depth zero, then classified, then checked
 * against the workspace capacity. The tag and value point into the input.
 * @pre The reader must be initialized. The storage for *event must be disjoint
 * from the reader, the workspace and the input bytes.
 * @return OPENTLV_OK with an event, OPENTLV_END when the input is exhausted with no
 * element open, OPENTLV_ERR_TRUNCATED for a root that extends past the input,
 * OPENTLV_ERR_NESTING for a child that extends past its parent's value,
 * OPENTLV_ERR_DEPTH when a constructed element needs a frame beyond the capacity,
 * the classifier's error, OPENTLV_ERR_NULL_ARG, or OPENTLV_ERR_INVALID_ARG for a
 * cursor beyond its bound, an invalid format or an invalid classification.
 * On every result other than OPENTLV_OK, the cursor, the workspace and *event
 * keep their previous values.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_tree_reader_next(opentlv_tree_reader_t *reader, opentlv_event_t *event);

/** As opentlv_tree_reader_next(), with an optional diagnostic overwritten on every
 * call. For truncation and nesting it identifies the first incomplete tag,
 * length or value, its offset from the start of the input, and the bytes it
 * requires and the bytes available up to the end of the parent or input.
 * Store the diagnostic separately from all other arguments and their buffers.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_tree_reader_next_with_diagnostic(
    opentlv_tree_reader_t *reader, opentlv_event_t *event, opentlv_diagnostic_t *diagnostic);

/**
 * @brief Move to the end of the innermost open element without reading its
 * remaining children.
 *
 * The next call to opentlv_tree_reader_next() publishes that element's END. The
 * skipped bytes are not framed or classified, so malformed or deeply nested
 * children inside them are not reported. The element's own extent was checked
 * before its BEGIN was published.
 * @pre The reader must be initialized.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, or OPENTLV_ERR_INVALID_ARG when no element is
 * open or the cursor is beyond its bound. On failure the cursor is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_tree_reader_skip(opentlv_tree_reader_t *reader);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_IO_READER_TREE_READER_H */
