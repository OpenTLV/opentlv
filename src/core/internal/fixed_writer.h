// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_INTERNAL_FIXED_WRITER_H
#define OPENTLV_CORE_INTERNAL_FIXED_WRITER_H

#include "opentlv/core/formats/fixed.h"
#include "diagnostic.h"
#include "fixed.h"
#include <string.h>

/* The caller has measured the entire element and checked destination capacity. */
static inline void opentlv_fixed_write_element(const opentlv_fixed_format_t *format,
                                               const opentlv_element_t *element, uint8_t *data)
{
    const size_t tag_size = element->tag.size;
    /* Measurement proved the length fits its field, and the whole element fits here. */
    opentlv_fixed_length_encode(format->length, element->value.size, data + tag_size);
    memcpy(data, element->tag.data, tag_size);
    if (element->value.size != 0) {
        memcpy(data + tag_size + format->length.size, element->value.data,
               (size_t)element->value.size);
    }
}

#endif /* OPENTLV_CORE_INTERNAL_FIXED_WRITER_H */
