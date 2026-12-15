// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_RESULT_HPP
#define OPENTLV_CORE_RESULT_HPP

#include "opentlv/core/attributes.h"
#include "opentlv/core/result.h"

namespace opentlv {

enum class result {
    ok = OPENTLV_OK,
    end = OPENTLV_END,
    truncated = OPENTLV_ERR_TRUNCATED,
    invalid_tag_size = OPENTLV_ERR_INVALID_TAG_SIZE,
    invalid_length = OPENTLV_ERR_INVALID_LENGTH,
    nesting = OPENTLV_ERR_NESTING,
    null_arg = OPENTLV_ERR_NULL_ARG,
    invalid_arg = OPENTLV_ERR_INVALID_ARG,
    allocation = OPENTLV_ERR_ALLOCATION,
    limit = OPENTLV_ERR_LIMIT,
    buffer_too_short = OPENTLV_ERR_BUFFER_TOO_SHORT,
    depth = OPENTLV_ERR_DEPTH,
    overflow = OPENTLV_ERR_OVERFLOW,
    native_size = OPENTLV_ERR_NATIVE_SIZE,
    unsupported = OPENTLV_ERR_UNSUPPORTED,
    malformed = OPENTLV_ERR_MALFORMED,
    callback = OPENTLV_ERR_CALLBACK
};

/** Groups of results that share recovery behavior. */
enum class result_category {
    success = OPENTLV_RESULT_CATEGORY_SUCCESS,
    end = OPENTLV_RESULT_CATEGORY_END,
    invalid_argument = OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT,
    malformed_data = OPENTLV_RESULT_CATEGORY_MALFORMED_DATA,
    truncated = OPENTLV_RESULT_CATEGORY_TRUNCATED,
    capacity = OPENTLV_RESULT_CATEGORY_CAPACITY,
    range = OPENTLV_RESULT_CATEGORY_RANGE,
    unknown = OPENTLV_RESULT_CATEGORY_UNKNOWN,
    unsupported = OPENTLV_RESULT_CATEGORY_UNSUPPORTED
};

/** Convert a result code representable by opentlv_result_t. */
OPENTLV_NODISCARD constexpr opentlv_result_t to_c(result code) noexcept
{
    return static_cast<opentlv_result_t>(code);
}

OPENTLV_NODISCARD constexpr result from_c(opentlv_result_t code) noexcept
{
    return static_cast<result>(code);
}

OPENTLV_NODISCARD constexpr opentlv_result_category_t to_c(result_category group) noexcept
{
    return static_cast<opentlv_result_category_t>(group);
}

OPENTLV_NODISCARD constexpr result_category from_c(opentlv_result_category_t group) noexcept
{
    return static_cast<result_category>(group);
}

/** Classify a C-representable result code. Unassigned codes yield result_category::unknown. */
OPENTLV_NODISCARD inline result_category category(result code) noexcept
{
    return from_c(opentlv_result_category(to_c(code)));
}

/** Describe a C-representable result code using the C library's read-only static string. */
OPENTLV_NODISCARD inline const char *result_string(result code) noexcept
{
    return opentlv_result_string(to_c(code));
}

} // namespace opentlv

#endif /* OPENTLV_CORE_RESULT_HPP */
