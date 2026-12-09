// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/reader/reader.h"
#include "../../core/internal/fixed.h"
#include "../internal/diagnostic.h"

/* Both entry points supply valid output pointers and a bounded input slice. */
static opentlv_result_t read_element(const uint8_t *data, size_t size,
                                     const opentlv_fixed_format_t *format,
                                     opentlv_element_t *out_element, size_t *consumed,
                                     opentlv_diagnostic_t *diagnostic)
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

opentlv_result_t opentlv_element_read(const uint8_t *data, size_t size,
                                      const opentlv_fixed_format_t *format,
                                      opentlv_element_t *out_element, size_t *consumed)
{
    return opentlv_element_read_with_diagnostic(data, size, format, out_element, consumed, NULL);
}

opentlv_result_t opentlv_element_read_with_diagnostic(const uint8_t *data, size_t size,
                                                      const opentlv_fixed_format_t *format,
                                                      opentlv_element_t *out_element,
                                                      size_t *consumed,
                                                      opentlv_diagnostic_t *diagnostic)
{
    if (!out_element || !consumed || (!data && size != 0)) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_NULL_ARG);
    }
    return read_element(data, size, format, out_element, consumed, diagnostic);
}

opentlv_result_t opentlv_reader_init(opentlv_reader_t *reader, const uint8_t *data, size_t size,
                                     const opentlv_fixed_format_t *format)
{
    if (!reader || (!data && size != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    size_t header_size;
    opentlv_result_t result = opentlv_fixed_format_header_size(format, &header_size);
    if (result == OPENTLV_OK) {
        const opentlv_reader_t initial = {data, size, 0, *format};
        *reader = initial;
    }
    return result;
}

opentlv_result_t opentlv_reader_next(opentlv_reader_t *reader, opentlv_element_t *out_element)
{
    return opentlv_reader_next_with_diagnostic(reader, out_element, NULL);
}

opentlv_result_t opentlv_reader_next_with_diagnostic(opentlv_reader_t *reader,
                                                     opentlv_element_t *out_element,
                                                     opentlv_diagnostic_t *diagnostic)
{
    if (!reader || !out_element || (!reader->data && reader->size != 0)) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_NULL_ARG);
    }
    if (reader->pos > reader->size) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_INVALID_ARG);
    }
    const uint8_t *start = reader->data;
    if (reader->pos != 0) {
        start += reader->pos;
    }
    size_t consumed;
    opentlv_result_t result = read_element(start, reader->size - reader->pos, &reader->format,
                                           out_element, &consumed, diagnostic);
    if (result == OPENTLV_OK) {
        reader->pos += consumed;
    } else if (diagnostic && result == OPENTLV_ERR_TRUNCATED) {
        diagnostic->offset += reader->pos;
    }
    return result;
}
