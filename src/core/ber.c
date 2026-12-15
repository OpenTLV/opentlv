// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/formats/ber.h"
#include <string.h>

/* The caller supplies a nonempty prefix. On truncation, width gives the
 * minimum number of identifier octets needed to continue. */
static opentlv_result_t identifier(const uint8_t *input, size_t size, size_t *width)
{
    const uint8_t first = input[0];
    *width = 1;
    if ((first & 0x1f) != 0x1f) {
        return (first & 0xdf) == 0 ? OPENTLV_ERR_MALFORMED : OPENTLV_OK;
    }
    *width = 2;
    if (size < 2) {
        return OPENTLV_ERR_TRUNCATED;
    }
    const uint8_t group = input[1];
    if (group < 31 || group == 0x80) {
        return OPENTLV_ERR_MALFORMED;
    }
    if (group < 0x80) {
        return OPENTLV_OK;
    }
    *width = 3;
    if (size < 3) {
        return OPENTLV_ERR_TRUNCATED;
    }
    return input[2] < 0x80 ? OPENTLV_OK : OPENTLV_ERR_MALFORMED;
}

static opentlv_kind_t intrinsic_kind(uint8_t first)
{
    return first & 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
}

static opentlv_result_t ber_classify(const void *context, const opentlv_tag_t *tag,
                                     opentlv_kind_t *kind)
{
    (void)context;
    size_t width;
    if (identifier(tag->data, tag->size, &width) != OPENTLV_OK || width != tag->size) {
        return OPENTLV_ERR_MALFORMED;
    }
    *kind = intrinsic_kind(tag->data[0]);
    return OPENTLV_OK;
}

static opentlv_result_t field_error(opentlv_format_diagnostic_t *diag, opentlv_result_t code,
                                    opentlv_diagnostic_field_t field, size_t offset,
                                    size_t required, size_t available)
{
    if (diag) {
        *diag = (opentlv_format_diagnostic_t){code, field,  1,        code == OPENTLV_ERR_TRUNCATED,
                                              1,    offset, required, available};
    }
    return code;
}

static opentlv_result_t ber_decode(const void *context, const uint8_t *input, size_t size,
                                   opentlv_framing_t *framing, opentlv_format_diagnostic_t *diag)
{
    (void)context;
    size_t tag;
    const opentlv_result_t code = identifier(input, size, &tag);
    if (code != OPENTLV_OK) {
        return field_error(diag, code, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0,
                           code == OPENTLV_ERR_TRUNCATED ? tag : 0, size);
    }
    const size_t available = size - tag;
    if (!available) {
        return field_error(diag, OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag, 1, 0);
    }
    size_t length = 1;
    opentlv_size_t value = input[tag];
    if (value >= 128) {
        if (value != 0x81 && value != 0x82) {
            return field_error(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag, 0,
                               available);
        }
        const opentlv_fixed_length_t field = {(size_t)value - 0x80, OPENTLV_BYTE_ORDER_BIG_ENDIAN};
        length += field.size;
        if (available > 1 && input[tag + 1] == 0) {
            return field_error(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag, 0,
                               available);
        }
        size_t consumed;
        if (opentlv_fixed_length_read(&field, input + tag + 1, available - 1, &value, &consumed) !=
            OPENTLV_OK) {
            return field_error(diag, OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag,
                               length, available);
        }
        if (value < 128) {
            return field_error(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag, 0,
                               available);
        }
    }
    const size_t prefix = tag + length;
    if (value > size - prefix) {
        return field_error(diag, OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_VALUE, prefix,
                           (size_t)value, size - prefix);
    }
    const size_t end = prefix + (size_t)value;
    *framing =
        (opentlv_framing_t){end, prefix, end, 0, tag, tag, length, 1, intrinsic_kind(input[0])};
    return OPENTLV_OK;
}

static opentlv_result_t ber_measure(const void *context, const opentlv_tag_t *tag,
                                    opentlv_size_t value, const opentlv_kind_t *kind,
                                    opentlv_measurement_t *out)
{
    (void)context;
    (void)kind;
    if (value > UINT16_MAX) {
        return OPENTLV_ERR_INVALID_LENGTH;
    }
    const size_t length = value < 128 ? 1u : (value <= UINT8_MAX ? 2u : 3u);
    *out = (opentlv_measurement_t){tag->size + length, value, 0};
    return OPENTLV_OK;
}

static opentlv_result_t ber_emit(const void *context, const opentlv_tag_t *tag,
                                 const opentlv_kind_t *kind, const opentlv_measurement_t *sizes,
                                 uint8_t *prefix, size_t prefix_size, uint8_t *trailer,
                                 size_t trailer_size, size_t *prefix_written,
                                 size_t *trailer_written)
{
    (void)context;
    (void)kind;
    (void)trailer;
    (void)trailer_size;
    memcpy(prefix, tag->data, tag->size);
    *prefix_written = prefix_size;
    *trailer_written = 0;
    if (sizes->value < 128) {
        prefix[tag->size] = (uint8_t)sizes->value;
        return OPENTLV_OK;
    }
    const opentlv_fixed_length_t field = {prefix_size - tag->size - 1,
                                          OPENTLV_BYTE_ORDER_BIG_ENDIAN};
    prefix[tag->size] = (uint8_t)(0x80 | field.size);
    size_t written;
    return opentlv_fixed_length_write(&field, sizes->value, prefix + tag->size + 1, field.size,
                                      &written);
}

opentlv_result_t opentlv_format_init_ber(opentlv_format_t *format)
{
    static const opentlv_format_ops_t ops = {NULL, ber_decode, ber_classify, ber_measure, ber_emit};
    const unsigned flags = OPENTLV_FORMAT_CAPABILITY_DECODE | OPENTLV_FORMAT_CAPABILITY_CLASSIFY |
                           OPENTLV_FORMAT_CAPABILITY_MEASURE | OPENTLV_FORMAT_CAPABILITY_EMIT |
                           OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ |
                           OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN |
                           OPENTLV_FORMAT_CAPABILITY_SIZE_PRESERVING;
    return opentlv_format_init(format, flags, &ops, NULL);
}
