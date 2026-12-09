// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_WRITER_WRITER_H
#define OPENTLV_IO_WRITER_WRITER_H

#include "opentlv/core/diagnostic.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/io/export.h"

/** @file
 * @brief Write complete fixed TLV elements into caller-owned storage.
 * @ingroup io
 */

#ifdef __cplusplus
extern "C" {
#endif

/** A cursor over a writable buffer. Initialize with opentlv_writer_init() and
 * treat the fields as read-only. The encoded prefix occupies data[0..pos).
 */
typedef struct opentlv_writer {
    uint8_t *data;                 /**< Start of the caller's output buffer. */
    size_t capacity;               /**< Writable bytes in the buffer. */
    size_t pos;                    /**< Bytes committed, or offset of the next element. */
    opentlv_fixed_format_t format; /**< Snapshot of the field widths and length byte order. */
} opentlv_writer_t;

/**
 * @brief Encode a tag, its fixed-width payload length, and its payload.
 *
 * format, element and written are required. data may be null only if
 * capacity is zero. A zero-length value may have a null data pointer.
 * @pre The element and format objects and their source bytes must be
 * disjoint from the bytes to be written. Store *written separately from
 * the destination, the input objects and their source bytes.
 *
 * @return OPENTLV_OK on success, with *written set to the encoded size.
 * OPENTLV_ERR_BUFFER_TOO_SHORT also sets *written to the exact required size,
 * including for a null destination with zero capacity. Other errors from
 * argument validation or opentlv_fixed_format_element_size() preserve *written.
 * Every error leaves the destination bytes unchanged.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_element_write(uint8_t *data, size_t capacity, const opentlv_fixed_format_t *format,
                      const opentlv_element_t *element, size_t *written);

/** As opentlv_element_write(), with an optional diagnostic overwritten on every call.
 * On short output it reports OPENTLV_DIAGNOSTIC_FIELD_ELEMENT at offset zero, the complete
 * encoded size required, and the supplied capacity.
 * Store the diagnostic separately from all other arguments and their buffers.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_element_write_with_diagnostic(
    uint8_t *data, size_t capacity, const opentlv_fixed_format_t *format,
    const opentlv_element_t *element, size_t *written, opentlv_diagnostic_t *diagnostic);

/**
 * @brief Borrow the output buffer, copy the format, and start at offset zero.
 *
 * data may be null only if capacity is zero. Keep the buffer writable
 * while using the writer. Initialization leaves its bytes untouched.
 * To reuse an initialized writer's format, pass &writer->format.
 * @pre Store the writer object outside the output buffer.
 * @return OPENTLV_OK on success, OPENTLV_ERR_NULL_ARG for a missing pointer, or
 * a format error from opentlv_fixed_format_header_size(). Failure preserves *writer.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_writer_init(
    opentlv_writer_t *writer, uint8_t *data, size_t capacity, const opentlv_fixed_format_t *format);

/**
 * @brief Append one complete element and advance by its encoded size.
 *
 * @pre Use an initialized writer. Store the element and its source bytes
 * separately from the writer object and the range being encoded. An
 * earlier, disjoint part of the same buffer may supply the tag or value.
 * @return OPENTLV_OK on success, OPENTLV_ERR_INVALID_ARG for a position beyond
 * capacity, or an error from opentlv_element_write(). Every error preserves the
 * cursor and the buffer. Use opentlv_fixed_format_element_size() to size a retry.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t
opentlv_writer_write(opentlv_writer_t *writer, const opentlv_element_t *element);

/** As opentlv_writer_write(), with the optional output of opentlv_element_write_with_diagnostic().
 * A short append reports the current cursor offset and remaining capacity.
 * Store the diagnostic separately from the writer, element and their buffers.
 */
OPENTLV_NODISCARD OPENTLV_IO_API opentlv_result_t opentlv_writer_write_with_diagnostic(
    opentlv_writer_t *writer, const opentlv_element_t *element, opentlv_diagnostic_t *diagnostic);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_IO_WRITER_WRITER_H */
