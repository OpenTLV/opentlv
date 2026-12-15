// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/reader/reader.h"
#include "../../core/internal/fixed_reader.h"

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
