// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_READER_READER_H
#define OPENTLV_IO_READER_READER_H

#include "opentlv/core/diagnostic.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/io/export.h"

/** @file
 * @brief Read fixed TLV elements from a complete, bounded input buffer.
 * @ingroup io
 */

#ifdef __cplusplus
extern "C" {
#endif

/** A cursor over borrowed bytes. Initialize with opentlv_reader_init() and treat
 * the fields as read-only. Copying an initialized reader creates an independent
 * cursor over the same bytes.
 */
typedef struct opentlv_reader {
    const uint8_t *data;           /**< Start of the caller's input buffer. */
    size_t size;                   /**< Number of readable input bytes. */
    size_t pos;                    /**< Byte offset of the next element, or size at end. */
    opentlv_fixed_format_t format; /**< Snapshot of the field widths and length byte order. */
} opentlv_reader_t;

/**
 * @brief Read the first complete element and report its total encoded size.
 *
 * All pointers are required except that data may be null when size is zero.
 * The caller supplies size readable bytes. On OPENTLV_OK, out_element borrows the
 * input and *consumed counts the tag, length and payload bytes. Trailing
 * bytes are available for subsequent reads. An empty value points just past
 * the header. Keep the backing bytes alive and unchanged while using a view.
 * @pre The storage for *out_element and *consumed must be disjoint from
 * each other and from the input bytes.
 *
 * @return OPENTLV_END for empty input with a valid format, OPENTLV_ERR_TRUNCATED if
 * a nonempty prefix lacks a complete header or payload, OPENTLV_ERR_NULL_ARG for
 * a missing pointer, OPENTLV_ERR_INVALID_ARG for invalid format settings, or
 * OPENTLV_ERR_OVERFLOW if the configured header size cannot fit size_t.
 * Both outputs are unchanged on every result other than OPENTLV_OK.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_element_read(const uint8_t *data, size_t size, const opentlv_fixed_format_t *format,
                     opentlv_element_t *out_element, size_t *consumed);

/** As opentlv_element_read(), with an optional diagnostic overwritten on every call.
 * On truncation it identifies the first incomplete field, its starting
 * offset within data, and its required and available byte counts.
 * Store the diagnostic separately from all other arguments and their buffers.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_element_read_with_diagnostic(
    const uint8_t *data, size_t size, const opentlv_fixed_format_t *format,
    opentlv_element_t *out_element, size_t *consumed, opentlv_diagnostic_t *diagnostic);

/**
 * @brief Validate and copy the format, borrow the input, and start at offset zero.
 *
 * data may be null when size is zero. Initialization does not inspect any
 * input bytes. The format may go out of scope after this call. To reuse
 * an initialized reader's format, pass &reader->format as the format.
 * @pre The reader object must occupy storage disjoint from the input bytes.
 * Keep those bytes alive and unchanged while using the reader or any view.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG, or OPENTLV_ERR_OVERFLOW.
 * On failure the previous reader is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_reader_init(opentlv_reader_t *reader, const uint8_t *data, size_t size,
                    const opentlv_fixed_format_t *format);

/**
 * @brief Publish the next borrowed element and advance past its payload.
 *
 * @pre The reader must be initialized. The storage for *out_element must
 * be disjoint from the entire reader object (including its format member)
 * and from the input bytes.
 *
 * The returned tag and value point into the input. The value is opaque.
 * Result codes and output lifetimes follow opentlv_element_read(). An offset
 * beyond the supplied input size returns OPENTLV_ERR_INVALID_ARG. On OPENTLV_END
 * or error, both the cursor and the output retain their previous values.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_reader_next(opentlv_reader_t *reader, opentlv_element_t *out_element);

/** As opentlv_reader_next(), with the optional output of opentlv_element_read_with_diagnostic().
 * Field offsets are measured from the beginning of the reader's input.
 * Store the diagnostic separately from the reader, input and output element.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_reader_next_with_diagnostic(
    opentlv_reader_t *reader, opentlv_element_t *out_element, opentlv_diagnostic_t *diagnostic);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_IO_READER_READER_H */
