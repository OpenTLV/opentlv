// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_SIZE_H
#define OPENTLV_CORE_SIZE_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/export.h"
#include "opentlv/core/result.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief Logical TLV byte counts and checked arithmetic.
 * @ingroup core
 */

/** Unsigned 64-bit byte count, independent of the selected wire width. */
typedef uint64_t opentlv_size_t;

/** Largest representable logical byte count. */
#define OPENTLV_SIZE_MAX UINT64_MAX

#ifdef __cplusplus
extern "C" {
#endif

/** Convert a logical count to a native byte count.
 * @return OPENTLV_OK on success, OPENTLV_ERR_NULL_ARG for a null output pointer,
 * or OPENTLV_ERR_NATIVE_SIZE when `count > SIZE_MAX`. On failure, the output
 * is unchanged. The caller must check the size of the actual buffer separately.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_size_to_native(opentlv_size_t count,
                                                                           size_t *out);

/** Add two logical byte counts.
 * @return OPENTLV_OK on success, OPENTLV_ERR_NULL_ARG for a null output pointer,
 * or OPENTLV_ERR_OVERFLOW when the sum exceeds OPENTLV_SIZE_MAX. On failure, the
 * output is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_size_add(opentlv_size_t a,
                                                                     opentlv_size_t b,
                                                                     opentlv_size_t *out);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_SIZE_H */
