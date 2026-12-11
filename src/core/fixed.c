// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/formats/fixed.h"
#include "internal/fixed.h"
#include "internal/validation.h"

OPENTLV_NODISCARD static int valid_length_field(opentlv_fixed_length_t field)
{
    return field.size >= 1 && field.size <= 8 &&
           (field.byte_order == OPENTLV_BYTE_ORDER_BIG_ENDIAN ||
            field.byte_order == OPENTLV_BYTE_ORDER_LITTLE_ENDIAN);
}

/* A full-width count always fits. Narrower fields use at most a 56-bit shift. */
OPENTLV_NODISCARD static int length_fits(size_t width, opentlv_size_t length)
{
    return width == 8 || length < (UINT64_C(1) << (8 * width));
}

opentlv_result_t opentlv_fixed_length_read(const opentlv_fixed_length_t *config,
                                           const uint8_t *data, size_t available,
                                           opentlv_size_t *length, size_t *consumed)
{
    if (!config || !length || !consumed || (!data && available != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_fixed_length_t field = *config;
    if (!valid_length_field(field)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (available < field.size) {
        *consumed = available;
        return OPENTLV_ERR_TRUNCATED;
    }
    *length = opentlv_fixed_length_decode(field, data);
    *consumed = field.size;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_fixed_length_write(const opentlv_fixed_length_t *config,
                                            opentlv_size_t length, uint8_t *data, size_t capacity,
                                            size_t *written)
{
    if (!config || !written || (!data && capacity != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_fixed_length_t field = *config;
    if (!valid_length_field(field)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (!length_fits(field.size, length)) {
        return OPENTLV_ERR_INVALID_LENGTH;
    }
    if (data) {
        if (capacity < field.size) {
            return OPENTLV_ERR_BUFFER_TOO_SHORT;
        }
        opentlv_fixed_length_encode(field, length, data);
    }
    *written = field.size;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD static int valid_format(const opentlv_fixed_format_t *format)
{
    return format->identifier.size != 0 && valid_length_field(format->length);
}

OPENTLV_NODISCARD static opentlv_result_t add_native_sizes(size_t a, size_t b, size_t *sum)
{
    if (a > SIZE_MAX - b) {
        return OPENTLV_ERR_OVERFLOW;
    }
    *sum = a + b;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_fixed_format_header_size(const opentlv_fixed_format_t *format,
                                                  size_t *size)
{
    if (!format || !size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!valid_format(format)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return add_native_sizes(format->identifier.size, format->length.size, size);
}

opentlv_result_t opentlv_fixed_format_element_size(const opentlv_fixed_format_t *format,
                                                   const opentlv_element_t *element, size_t *size)
{
    if (!format || !element || !size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!valid_format(format)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (!element->tag.data && element->tag.size != 0) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (element->tag.size != format->identifier.size) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    opentlv_result_t result = opentlv_value_check(element->value.data, element->value.size);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (!length_fits(format->length.size, element->value.size)) {
        return OPENTLV_ERR_INVALID_LENGTH;
    }
    size_t header_size;
    result = add_native_sizes(format->identifier.size, format->length.size, &header_size);
    if (result != OPENTLV_OK) {
        return result;
    }
    return add_native_sizes(header_size, (size_t)element->value.size, size);
}
