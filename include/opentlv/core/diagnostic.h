// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_DIAGNOSTIC_H
#define OPENTLV_CORE_DIAGNOSTIC_H

#include "opentlv/core/result.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief Byte counts and positions reported by bounded fixed TLV operations.
 * @ingroup core
 */

/** Part of an element for which byte counts are available. */
typedef enum opentlv_diagnostic_field {
    OPENTLV_DIAGNOSTIC_FIELD_NONE = 0, /**< No field or byte counts apply. */
    OPENTLV_DIAGNOSTIC_FIELD_TAG,      /**< Incomplete input tag. */
    OPENTLV_DIAGNOSTIC_FIELD_LENGTH,   /**< Incomplete input length field. */
    OPENTLV_DIAGNOSTIC_FIELD_VALUE,    /**< Incomplete input payload. */
    OPENTLV_DIAGNOSTIC_FIELD_ELEMENT,  /**< Insufficient space for the entire output element. */
    OPENTLV_DIAGNOSTIC_FIELD_FRAMING,  /**< Format-specific framing. */
    OPENTLV_DIAGNOSTIC_FIELD_TRAILER   /**< Closing octets of an indefinite element. */
} opentlv_diagnostic_field_t;

/**
 * Optional caller-owned output, fully populated on every diagnostic call.
 * offset is relative to the start of the buffer supplied to the one-shot
 * operation or to cursor initialization. Counts refer to the indicated
 * field and can represent both a wire length and a native buffer size.
 * When field is OPENTLV_DIAGNOSTIC_FIELD_NONE, offset, required and available are zero.
 */
typedef struct opentlv_diagnostic {
    opentlv_result_t
        result; /**< Same result as the return value, including OPENTLV_OK and OPENTLV_END. */
    opentlv_diagnostic_field_t
        field;           /**< Input field on truncation, whole element on short output. */
    size_t offset;       /**< First byte of the field, or the start of the proposed write. */
    uintmax_t required;  /**< Complete size of this field or output element in bytes. */
    uintmax_t available; /**< Bytes available from offset for this field or element. */
} opentlv_diagnostic_t;

#endif /* OPENTLV_CORE_DIAGNOSTIC_H */
