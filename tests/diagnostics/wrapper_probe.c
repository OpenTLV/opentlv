// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/tlv.h>

/* Keep an optimized C99 caller at the same measurement boundary as each
 * C++ caller. Both select a null diagnostic at compile time. */
opentlv_result_category_t c_category(opentlv_result_t code)
{
    return opentlv_result_category(code);
}

opentlv_result_t c_value(const uint8_t *data, opentlv_size_t size, opentlv_value_t *out)
{
    return opentlv_value_init(data, size, out);
}

opentlv_result_t c_measure(const opentlv_fixed_format_t *format, const opentlv_element_t *element,
                           size_t *size)
{
    return opentlv_fixed_format_element_size(format, element, size);
}

opentlv_result_t c_read(const uint8_t *data, size_t size, const opentlv_fixed_format_t *format,
                        opentlv_element_t *out, size_t *count)
{
    return opentlv_element_read_with_diagnostic(data, size, format, out, count, NULL);
}

opentlv_result_t c_next(opentlv_reader_t *cursor, opentlv_element_t *out)
{
    return opentlv_reader_next_with_diagnostic(cursor, out, NULL);
}

opentlv_result_t c_write(uint8_t *data, size_t capacity, const opentlv_fixed_format_t *format,
                         const opentlv_element_t *source, size_t *count)
{
    return opentlv_element_write_with_diagnostic(data, capacity, format, source, count, NULL);
}

opentlv_result_t c_append(opentlv_writer_t *cursor, const opentlv_element_t *source)
{
    return opentlv_writer_write_with_diagnostic(cursor, source, NULL);
}
