// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/size.h"

opentlv_result_t opentlv_size_to_native(opentlv_size_t count, size_t *out)
{
    if (out == NULL) {
        return OPENTLV_ERR_NULL_ARG;
    }
#if SIZE_MAX < OPENTLV_SIZE_MAX
    if (count > SIZE_MAX) {
        return OPENTLV_ERR_NATIVE_SIZE;
    }
#endif
    *out = (size_t)count;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_size_add(opentlv_size_t a, opentlv_size_t b, opentlv_size_t *out)
{
    if (out == NULL) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (b > OPENTLV_SIZE_MAX - a) {
        return OPENTLV_ERR_OVERFLOW;
    }
    *out = a + b;
    return OPENTLV_OK;
}
