// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_INTERNAL_FIXED_H
#define OPENTLV_CORE_INTERNAL_FIXED_H

#include "opentlv/core/field/fixed.h"

/* A full-width count always fits. Narrower fields use at most a 56-bit shift. */
OPENTLV_NODISCARD static inline int opentlv_fixed_length_fits(size_t width, opentlv_size_t length)
{
    return width == 8 || length < (UINT64_C(1) << (8 * width));
}

/* The field is valid and data contains at least field.size readable bytes. */
OPENTLV_NODISCARD static inline opentlv_size_t
opentlv_fixed_length_decode(opentlv_fixed_length_t field, const uint8_t *data)
{
    opentlv_size_t length;
    if (field.byte_order == OPENTLV_BYTE_ORDER_LITTLE_ENDIAN) {
        length = data[field.size - 1];
        for (size_t i = field.size - 1; i > 0; --i) {
            length = (length << 8) | data[i - 1];
        }
    } else {
        length = data[0];
        for (size_t i = 1; i < field.size; ++i) {
            length = (length << 8) | data[i];
        }
    }
    return length;
}

/* The field is valid, length fits, and data has at least field.size writable bytes. */
static inline void opentlv_fixed_length_encode(opentlv_fixed_length_t field, opentlv_size_t length,
                                               uint8_t *data)
{
    if (field.byte_order == OPENTLV_BYTE_ORDER_LITTLE_ENDIAN) {
        data[0] = (uint8_t)length;
        for (size_t i = 1; i < field.size; ++i) {
            length >>= 8;
            data[i] = (uint8_t)length;
        }
    } else {
        data[field.size - 1] = (uint8_t)length;
        for (size_t i = field.size - 1; i > 0; --i) {
            length >>= 8;
            data[i - 1] = (uint8_t)length;
        }
    }
}

#endif /* OPENTLV_CORE_INTERNAL_FIXED_H */
