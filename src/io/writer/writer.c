// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/writer/writer.h"
#include "../../core/internal/fixed.h"
#include "../internal/diagnostic.h"

#include <string.h>

/* Both entry points supply a valid count pointer and a bounded output slice. */
static opentlv_result_t write_element(uint8_t *data, size_t capacity,
                                      const opentlv_fixed_format_t *format,
                                      const opentlv_element_t *element, size_t *written,
                                      opentlv_diagnostic_t *diagnostic)
{
    size_t required;
    opentlv_result_t result = opentlv_fixed_format_element_size(format, element, &required);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
#ifdef __clang_analyzer__
    /* Successful measurement in Core includes a nonempty tag and length field. */
    __builtin_assume(required > 0);
#endif
    if (required > capacity) {
        *written = required;
        if (diagnostic) {
            opentlv_diagnostic_set_field(diagnostic, OPENTLV_ERR_BUFFER_TOO_SHORT,
                                         OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, 0, required, capacity);
        }
        return OPENTLV_ERR_BUFFER_TOO_SHORT;
    }

    const size_t tag_size = element->tag.size;
    /* Measurement proved the length fits its field, and the whole element fits here. */
    opentlv_fixed_length_encode(format->length, element->value.size, data + tag_size);
    memcpy(data, element->tag.data, tag_size);
    if (element->value.size != 0) {
        memcpy(data + tag_size + format->length.size, element->value.data,
               (size_t)element->value.size);
    }
    *written = required;
    return opentlv_diagnostic_report(diagnostic, OPENTLV_OK);
}

opentlv_result_t opentlv_element_write(uint8_t *data, size_t capacity,
                                       const opentlv_fixed_format_t *format,
                                       const opentlv_element_t *element, size_t *written)
{
    return opentlv_element_write_with_diagnostic(data, capacity, format, element, written, NULL);
}

opentlv_result_t opentlv_element_write_with_diagnostic(uint8_t *data, size_t capacity,
                                                       const opentlv_fixed_format_t *format,
                                                       const opentlv_element_t *element,
                                                       size_t *written,
                                                       opentlv_diagnostic_t *diagnostic)
{
    if (!written || (!data && capacity != 0)) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_NULL_ARG);
    }
    return write_element(data, capacity, format, element, written, diagnostic);
}

opentlv_result_t opentlv_writer_init(opentlv_writer_t *writer, uint8_t *data, size_t capacity,
                                     const opentlv_fixed_format_t *format)
{
    if (!writer || (!data && capacity != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    size_t header_size;
    opentlv_result_t result = opentlv_fixed_format_header_size(format, &header_size);
    if (result == OPENTLV_OK) {
        const opentlv_writer_t initial = {data, capacity, 0, *format};
        *writer = initial;
    }
    return result;
}

opentlv_result_t opentlv_writer_write(opentlv_writer_t *writer, const opentlv_element_t *element)
{
    return opentlv_writer_write_with_diagnostic(writer, element, NULL);
}

opentlv_result_t opentlv_writer_write_with_diagnostic(opentlv_writer_t *writer,
                                                      const opentlv_element_t *element,
                                                      opentlv_diagnostic_t *diagnostic)
{
    if (!writer || (!writer->data && writer->capacity != 0)) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_NULL_ARG);
    }
    if (writer->pos > writer->capacity) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_INVALID_ARG);
    }
    uint8_t *dest = writer->data;
    if (writer->pos != 0) {
        dest += writer->pos;
    }
    size_t written;
    opentlv_result_t result = write_element(dest, writer->capacity - writer->pos, &writer->format,
                                            element, &written, diagnostic);
    if (result == OPENTLV_OK) {
        writer->pos += written;
    } else if (diagnostic && result == OPENTLV_ERR_BUFFER_TOO_SHORT) {
        diagnostic->offset = writer->pos;
    }
    return result;
}
