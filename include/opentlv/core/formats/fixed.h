// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_FORMATS_FIXED_H
#define OPENTLV_CORE_FORMATS_FIXED_H

#include "opentlv/core/element.h"
#include "opentlv/core/field/fixed.h"

/** @file
 * @brief Fixed TLV wire layout and checked element measurement.
 * @ingroup core
 */

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Tag bytes followed by a fixed-width payload length and the payload. */
typedef struct opentlv_fixed_format {
    opentlv_fixed_identifier_t identifier; /**< Width of the opaque tag. */
    opentlv_fixed_length_t length;         /**< Width and byte order of the length. */
} opentlv_fixed_format_t;

/**
 * @brief Validate the format and return its tag-plus-length width in octets.
 *
 * Both pointers are required. The tag width must be positive. The length
 * width must be 1 through 8 and its byte order must be big- or little-endian.
 * @return OPENTLV_OK on success, OPENTLV_ERR_NULL_ARG for a null pointer,
 * OPENTLV_ERR_INVALID_ARG for an invalid format, or OPENTLV_ERR_OVERFLOW if the
 * header exceeds SIZE_MAX. On failure *size is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t
opentlv_fixed_format_header_size(const opentlv_fixed_format_t *format, size_t *size);

/**
 * @brief Validate an element for the format and measure its total wire size.
 *
 * The tag width must match the format. A zero-length value may use NULL.
 * The logical value size must fit both the length field and size_t. A total
 * above SIZE_MAX returns OPENTLV_ERR_OVERFLOW. No tag or value bytes are read.
 * All pointers are required. On any error *size is unchanged.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG (format),
 * OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_ERR_NATIVE_SIZE, OPENTLV_ERR_INVALID_LENGTH,
 * or OPENTLV_ERR_OVERFLOW.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_fixed_format_element_size(
    const opentlv_fixed_format_t *format, const opentlv_element_t *element, size_t *size);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_FORMATS_FIXED_H */
