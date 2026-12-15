// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/result.h"

struct result_info {
    opentlv_result_category_t category;
    const char *message;
};

OPENTLV_NODISCARD static struct result_info describe(opentlv_result_t result)
{
    switch (result) {
    case OPENTLV_OK:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_SUCCESS, "success"};
    case OPENTLV_END:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_END, "end of input"};
    case OPENTLV_ERR_TRUNCATED:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_TRUNCATED, "truncated input"};
    case OPENTLV_ERR_INVALID_TAG_SIZE:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_MALFORMED_DATA, "invalid tag size"};
    case OPENTLV_ERR_INVALID_LENGTH:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_MALFORMED_DATA, "invalid length"};
    case OPENTLV_ERR_NESTING:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_MALFORMED_DATA,
                                    "element exceeds its parent"};
    case OPENTLV_ERR_NULL_ARG:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT, "null argument"};
    case OPENTLV_ERR_INVALID_ARG:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT, "invalid argument"};
    case OPENTLV_ERR_ALLOCATION:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_CAPACITY, "allocation failed"};
    case OPENTLV_ERR_LIMIT:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_CAPACITY, "limit exceeded"};
    case OPENTLV_ERR_BUFFER_TOO_SHORT:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_CAPACITY, "output buffer too short"};
    case OPENTLV_ERR_DEPTH:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_CAPACITY,
                                    "nesting depth exceeds limit"};
    case OPENTLV_ERR_OVERFLOW:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_RANGE, "size overflow"};
    case OPENTLV_ERR_NATIVE_SIZE:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_RANGE, "size exceeds SIZE_MAX"};
    case OPENTLV_ERR_UNSUPPORTED:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_UNSUPPORTED, "unsupported operation"};
    case OPENTLV_ERR_MALFORMED:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_MALFORMED_DATA, "malformed framing"};
    case OPENTLV_ERR_CALLBACK:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT,
                                    "invalid callback result"};
    default:
        return (struct result_info){OPENTLV_RESULT_CATEGORY_UNKNOWN, "unknown result"};
    }
}

opentlv_result_category_t opentlv_result_category(opentlv_result_t result)
{
    return describe(result).category;
}

const char *opentlv_result_string(opentlv_result_t result)
{
    return describe(result).message;
}
