// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_INTERNAL_VALIDATION_H
#define OPENTLV_CORE_INTERNAL_VALIDATION_H

#include "opentlv/core/size.h"

OPENTLV_NODISCARD static inline opentlv_result_t opentlv_value_check(const uint8_t *data,
                                                                     opentlv_size_t size)
{
    if (!data && size != 0) {
        return OPENTLV_ERR_NULL_ARG;
    }
#if SIZE_MAX < OPENTLV_SIZE_MAX
    if (size > SIZE_MAX) {
        return OPENTLV_ERR_NATIVE_SIZE;
    }
#endif
    return OPENTLV_OK;
}

#endif /* OPENTLV_CORE_INTERNAL_VALIDATION_H */
