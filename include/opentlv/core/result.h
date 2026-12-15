// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_RESULT_H
#define OPENTLV_CORE_RESULT_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/export.h"

/** @file
 * @brief Results shared by the Core, IO and Document operations.
 * @ingroup core
 */

/** Outcome of a checked operation. Readers return OPENTLV_END on normal exhaustion. */
typedef enum opentlv_result {
    OPENTLV_OK = 0,                    /**< The operation succeeded. */
    OPENTLV_END = 1,                   /**< The input ended at an element boundary. */
    OPENTLV_ERR_TRUNCATED = 3,         /**< Input ended inside a field or element. */
    OPENTLV_ERR_INVALID_TAG_SIZE = 5,  /**< The tag width differs from the format's width. */
    OPENTLV_ERR_INVALID_LENGTH = 6,    /**< The length falls outside the format's range. */
    OPENTLV_ERR_NESTING = 7,           /**< A child element extends beyond its parent's value. */
    OPENTLV_ERR_NULL_ARG = 10,         /**< A required pointer was null. */
    OPENTLV_ERR_INVALID_ARG = 11,      /**< An argument or format setting is invalid. */
    OPENTLV_ERR_ALLOCATION = 12,       /**< The allocator could not supply the requested storage. */
    OPENTLV_ERR_LIMIT = 13,            /**< The operation would exceed a configured limit. */
    OPENTLV_ERR_BUFFER_TOO_SHORT = 14, /**< The destination has insufficient capacity. */
    OPENTLV_ERR_DEPTH = 15,            /**< Nesting exceeds the workspace or depth limit. */
    OPENTLV_ERR_OVERFLOW = 16,         /**< A size calculation exceeded its result type's range. */
    OPENTLV_ERR_NATIVE_SIZE = 17,      /**< A logical size cannot be represented by size_t. */
    OPENTLV_ERR_UNSUPPORTED = 18,      /**< The descriptor lacks a required capability. */
    OPENTLV_ERR_MALFORMED = 19,        /**< Framing violates the wire profile. */
    OPENTLV_ERR_CALLBACK = 20          /**< A custom operation violated its contract. */
} opentlv_result_t;

/** Groups related operation outcomes for callers that share recovery logic. */
typedef enum {
    OPENTLV_RESULT_CATEGORY_SUCCESS = 0, /**< OPENTLV_OK. */
    OPENTLV_RESULT_CATEGORY_END = 1,     /**< OPENTLV_END at an element boundary. */
    OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT =
        2, /**< OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG. */
    OPENTLV_RESULT_CATEGORY_MALFORMED_DATA =
        3, /**< OPENTLV_ERR_INVALID_TAG_SIZE or OPENTLV_ERR_INVALID_LENGTH
                                           for an element that cannot be encoded in its format,
                                           or OPENTLV_ERR_NESTING for a child outside its parent. */
    OPENTLV_RESULT_CATEGORY_TRUNCATED = 4, /**< OPENTLV_ERR_TRUNCATED for incomplete input. */
    OPENTLV_RESULT_CATEGORY_CAPACITY =
        5,                               /**< OPENTLV_ERR_BUFFER_TOO_SHORT for an undersized output,
                                           OPENTLV_ERR_DEPTH for an undersized workspace or depth
                                           limit, OPENTLV_ERR_ALLOCATION for failed allocation, or
                                           OPENTLV_ERR_LIMIT for another exceeded limit. */
    OPENTLV_RESULT_CATEGORY_RANGE = 6,   /**< OPENTLV_ERR_OVERFLOW or OPENTLV_ERR_NATIVE_SIZE. */
    OPENTLV_RESULT_CATEGORY_UNKNOWN = 7, /**< Unrecognized result code. */
    OPENTLV_RESULT_CATEGORY_UNSUPPORTED = 8 /**< Operation unavailable. */
} opentlv_result_category_t;

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Classify a result code. Unrecognized codes return OPENTLV_RESULT_CATEGORY_UNKNOWN. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_category_t
opentlv_result_category(opentlv_result_t result);

/**
 * @brief Describe a result code in English for logs and diagnostics.
 *
 * The returned non-null string is read-only and has static storage duration.
 * Unrecognized codes return "unknown result".
 */
OPENTLV_NODISCARD OPENTLV_CORE_API const char *opentlv_result_string(opentlv_result_t result);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_RESULT_H */
