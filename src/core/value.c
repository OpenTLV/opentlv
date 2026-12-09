// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/value.h"
#include "internal/validation.h"

opentlv_result_t opentlv_value_init(const uint8_t *data, opentlv_size_t size, opentlv_value_t *out)
{
    if (out == NULL) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_result_t result = opentlv_value_check(data, size);
    if (result == OPENTLV_OK) {
        *out = (opentlv_value_t){data, size};
    }
    return result;
}

opentlv_result_t opentlv_value_validate(const opentlv_value_t *value)
{
    if (value == NULL) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return opentlv_value_check(value->data, value->size);
}
