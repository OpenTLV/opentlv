// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_INTERNAL_FIXED_READER_H
#define OPENTLV_CORE_INTERNAL_FIXED_READER_H

#include "opentlv/core/formats/fixed.h"
#include "diagnostic.h"
#include "fixed.h"

/* Both entry points supply valid output pointers and a bounded input slice. */
OPENTLV_NODISCARD static opentlv_result_t
read_element(const uint8_t *data, size_t size, const opentlv_fixed_format_t *format,
             opentlv_element_t *out_element, size_t *consumed, opentlv_diagnostic_t *diagnostic)
{
    size_t header_size;
    opentlv_result_t result = opentlv_fixed_format_header_size(format, &header_size);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
    if (size == 0) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_END);
    }
    if (size < header_size) {
        if (diagnostic) {
            const size_t tag_size = format->identifier.size;
            if (size < tag_size) {
                opentlv_diagnostic_set_field(diagnostic, OPENTLV_ERR_TRUNCATED,
                                             OPENTLV_DIAGNOSTIC_FIELD_TAG, 0, tag_size, size);
            } else {
                opentlv_diagnostic_set_field(diagnostic, OPENTLV_ERR_TRUNCATED,
                                             OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag_size,
                                             format->length.size, size - tag_size);
            }
        }
        return OPENTLV_ERR_TRUNCATED;
    }

    const size_t tag_size = format->identifier.size;
    /* The complete, validated header contains all length octets. */
    const opentlv_size_t value_size = opentlv_fixed_length_decode(format->length, data + tag_size);
    /* Compare before narrowing the wire count or adding it to an offset. */
    if (value_size > size - header_size) {
        if (diagnostic) {
            opentlv_diagnostic_set_field(diagnostic, OPENTLV_ERR_TRUNCATED,
                                         OPENTLV_DIAGNOSTIC_FIELD_VALUE, header_size, value_size,
                                         size - header_size);
        }
        return OPENTLV_ERR_TRUNCATED;
    }
    const opentlv_element_t element = {{data, tag_size}, {data + header_size, value_size}};
    *out_element = element;
    *consumed = header_size + (size_t)value_size;
    return opentlv_diagnostic_report(diagnostic, OPENTLV_OK);
}

#endif /* OPENTLV_CORE_INTERNAL_FIXED_READER_H */
