// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_TREE_WRITER_H
#define OPENTLV_IO_TREE_WRITER_H

#include "opentlv/core/diagnostic.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/core/structure.h"
#include "opentlv/io/export.h"

/** @file
 * @brief Encode structural events into a bounded Fixed TLV output buffer.
 * @ingroup io
 */

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize with tlv_tree_writer_init() and treat the fields as read-only.
 * Copies share the output and workspace. Use only one copy after copying.
 */
typedef struct tlv_tree_writer {
    uint8_t *data;               /**< Start of the caller's output buffer. */
    size_t capacity;             /**< Writable bytes in the buffer. */
    size_t pos;                  /**< Offset of the next append. */
    tlv_fixed_format_t format;   /**< Snapshot of the format. */
    tlv_classifier_t classifier; /**< Snapshot of the caller's tag policy. */
    tlv_frame_t *frames;         /**< Caller-owned workspace for open elements. */
    size_t frame_capacity;       /**< Number of available frames. */
    size_t depth;                /**< Number of open constructed elements. */
} tlv_tree_writer_t;

/** @brief Borrow the output and workspace and start an empty stream.
 * data and frames may be null when their corresponding capacities are zero.
 * The format and classifier are copied, and the callback context must stay
 * valid while the writer uses it. The writer, output and workspace must
 * occupy disjoint storage. Initialization leaves all bytes and frames alone.
 * @return TLV_OK, TLV_ERR_NULL_ARG, or a format error from tlv_fixed_header_size().
 * On failure the previous cursor is unchanged.
 */
TLV_NODISCARD OPENTLV_IO_API tlv_result_t tlv_tree_writer_init(
    tlv_tree_writer_t *writer, uint8_t *data, size_t capacity, const tlv_fixed_format_t *format,
    const tlv_classifier_t *classifier, tlv_frame_t *frames, size_t frame_capacity);

/** @brief Append one event. BEGIN reserves a header for a constructed tag,
 * ELEMENT appends a primitive tag and value, and END fills the reserved
 * length of the innermost open element. Its length bytes are unspecified
 * until that END. A complete stream occupies data[0..pos) at depth zero.
 * The writer ignores event depth, offset, the BEGIN value and the END element.
 * @pre Use an initialized writer. Store the event and its source bytes
 * separately from the writer, workspace and bytes being written. Source
 * bytes may come from a disjoint, completed prefix of the same buffer.
 * @return TLV_OK, an argument, measurement or classifier error,
 * TLV_ERR_DEPTH for exhausted frames, TLV_ERR_INVALID_LENGTH for an
 * unrepresentable parent length, or TLV_ERR_BUFFER_TOO_SHORT for exhausted
 * output. Invalid sequences and classification mismatches return
 * TLV_ERR_INVALID_ARG. Every failure preserves the cursor, frames and output.
 */
TLV_NODISCARD OPENTLV_IO_API tlv_result_t tlv_tree_writer_write(tlv_tree_writer_t *writer,
                                                                const tlv_event_t *event);

/** As tlv_tree_writer_write(), with an optional diagnostic overwritten on
 * every call. Short output reports TLV_FIELD_ELEMENT at pos with the size
 * of the proposed append and the remaining space. Keep the diagnostic
 * separate from all other arguments and their buffers.
 */
TLV_NODISCARD OPENTLV_IO_API tlv_result_t tlv_tree_writer_write_with_diagnostic(
    tlv_tree_writer_t *writer, const tlv_event_t *event, tlv_diagnostic_t *diagnostic);

/** @brief Check that every BEGIN has closed. Returns TLV_OK for a balanced
 * stream, including an empty one, or TLV_ERR_INVALID_ARG for an open element.
 * This check preserves all state and can be repeated or followed by more roots.
 * @pre Use an initialized writer.
 */
TLV_NODISCARD OPENTLV_IO_API tlv_result_t tlv_tree_writer_finish(const tlv_tree_writer_t *writer);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_IO_TREE_WRITER_H */
