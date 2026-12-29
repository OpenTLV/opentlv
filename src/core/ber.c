// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/formats/ber.h"
#include "internal/variable.h"
#include <string.h>

static const opentlv_variable_identifier_t tag_wire = {0x1f, 0x80, 7};
static const opentlv_variable_length_t definite_wire = {0x80, 126};

static opentlv_result_t identifier_width(const uint8_t *input, size_t size, size_t limit,
                                         size_t *width)
{
    if (!size) {
        *width = 1;
        return OPENTLV_ERR_TRUNCATED;
    }
    /* UNIVERSAL zero is reserved in either kind. */
    if ((input[0] & 0xdf) == 0) {
        return OPENTLV_ERR_MALFORMED;
    }
    return opentlv_variable_identifier_width(&tag_wire, input, size, limit, width);
}

static opentlv_kind_t intrinsic_kind(uint8_t first)
{
    return first & 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
}

static opentlv_result_t report(opentlv_format_diagnostic_t *diag, opentlv_result_t result,
                               opentlv_diagnostic_field_t field, size_t offset, size_t required,
                               size_t available)
{
    if (diag) {
        const int located = field != OPENTLV_DIAGNOSTIC_FIELD_NONE;
        *diag = (opentlv_format_diagnostic_t){result,  field,  located,  required != 0,
                                              located, offset, required, available};
    }
    return result;
}

static opentlv_result_t ber_status(opentlv_format_diagnostic_t *diag, opentlv_result_t result)
{
    return report(diag, result, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0);
}

opentlv_ber_limits_t opentlv_ber_default_limits(void)
{
    return (opentlv_ber_limits_t){11, UINT64_MAX, 32};
}

opentlv_result_t opentlv_ber_identifier_read(const opentlv_ber_limits_t *limits,
                                             const uint8_t *input, size_t size,
                                             opentlv_ber_identifier_t *out,
                                             opentlv_format_diagnostic_t *diag)
{
    const opentlv_diagnostic_field_t field = OPENTLV_DIAGNOSTIC_FIELD_TAG;
    if (!limits || !out || (!input && size)) {
        return ber_status(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (!limits->max_tag_octets) {
        return ber_status(diag, OPENTLV_ERR_INVALID_ARG);
    }
    size_t width;
    const opentlv_result_t code = identifier_width(input, size, limits->max_tag_octets, &width);
    if (code != OPENTLV_OK) {
        return report(diag, code, field, 0, size ? 0 : width, size);
    }
    *out = (opentlv_ber_identifier_t){
        {input, width}, (opentlv_ber_class_t)(input[0] >> 6), intrinsic_kind(input[0])};
    return ber_status(diag, OPENTLV_OK);
}

opentlv_result_t opentlv_ber_identifier_number(const opentlv_ber_limits_t *limits,
                                               opentlv_tag_t raw, uint64_t *number,
                                               opentlv_format_diagnostic_t *diag)
{
    if (!number) {
        return ber_status(diag, OPENTLV_ERR_NULL_ARG);
    }
    opentlv_ber_identifier_t id;
    const opentlv_result_t result =
        opentlv_ber_identifier_read(limits, raw.data, raw.size, &id, diag);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (id.raw.size != raw.size) {
        return report(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0, 0, raw.size);
    }
    if (raw.size == 1) {
        *number = raw.data[0] & tag_wire.escape;
        return OPENTLV_OK;
    }
    const opentlv_result_t code =
        opentlv_variable_read_groups(raw.data + 1, raw.size - 1, tag_wire.digit_bits, number);
    if (code != OPENTLV_OK) {
        return report(diag, code, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0, 0, raw.size);
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_ber_identifier_measure(const opentlv_ber_limits_t *limits,
                                                opentlv_ber_class_t tag_class, opentlv_kind_t kind,
                                                uint64_t number, size_t *size)
{
    if (!limits || !size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!limits->max_tag_octets || (unsigned)tag_class > OPENTLV_BER_CLASS_PRIVATE ||
        (kind != OPENTLV_KIND_PRIMITIVE && kind != OPENTLV_KIND_CONSTRUCTED)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (tag_class == OPENTLV_BER_CLASS_UNIVERSAL && !number) {
        return OPENTLV_ERR_MALFORMED;
    }
    const size_t width = opentlv_variable_width(number, tag_wire.escape, tag_wire.digit_bits);
    if (width > limits->max_tag_octets) {
        return OPENTLV_ERR_LIMIT;
    }
    *size = width;
    return OPENTLV_OK;
}

static opentlv_result_t short_output(size_t width, size_t capacity, size_t *written,
                                     opentlv_format_diagnostic_t *diag)
{
    *written = width;
    return report(diag, OPENTLV_ERR_BUFFER_TOO_SHORT, OPENTLV_DIAGNOSTIC_FIELD_ELEMENT, 0, width,
                  capacity);
}

opentlv_result_t opentlv_ber_identifier_encode(const opentlv_ber_limits_t *limits,
                                               opentlv_ber_class_t tag_class, opentlv_kind_t kind,
                                               uint64_t number, uint8_t *output, size_t capacity,
                                               size_t *written, opentlv_format_diagnostic_t *diag)
{
    if (!written || (!output && capacity)) {
        return ber_status(diag, OPENTLV_ERR_NULL_ARG);
    }
    size_t width;
    const opentlv_result_t result =
        opentlv_ber_identifier_measure(limits, tag_class, kind, number, &width);
    if (result != OPENTLV_OK) {
        return ber_status(diag, result);
    }
    if (!output || capacity < width) {
        return short_output(width, capacity, written, diag);
    }
    const unsigned prefix =
        ((unsigned)tag_class << 6) | (kind == OPENTLV_KIND_CONSTRUCTED ? 0x20u : 0u);
    output[0] = (uint8_t)(prefix | (width == 1 ? number : tag_wire.escape));
    opentlv_variable_write_groups(number, output + 1, width - 1, tag_wire.digit_bits,
                                  tag_wire.continuation);
    *written = width;
    return ber_status(diag, OPENTLV_OK);
}

opentlv_result_t opentlv_ber_length_read(const uint8_t *input, size_t size, uint64_t *count,
                                         size_t *consumed, opentlv_format_diagnostic_t *diag)
{
    const opentlv_diagnostic_field_t field = OPENTLV_DIAGNOSTIC_FIELD_LENGTH;
    if (!count || !consumed || (!input && size)) {
        return ber_status(diag, OPENTLV_ERR_NULL_ARG);
    }
    size_t width;
    const opentlv_result_t code =
        opentlv_variable_length_read(&definite_wire, input, size, count, &width);
    if (code != OPENTLV_OK) {
        return report(diag, code, field, 0, code == OPENTLV_ERR_TRUNCATED ? width : 0, size);
    }
    *consumed = width;
    return ber_status(diag, OPENTLV_OK);
}

static size_t length_width(uint64_t count)
{
    return opentlv_variable_width(count, definite_wire.long_form, 8);
}

opentlv_result_t opentlv_ber_length_measure(uint64_t count, size_t *size)
{
    if (!size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    *size = length_width(count);
    return OPENTLV_OK;
}

opentlv_result_t opentlv_ber_length_encode(uint64_t count, uint8_t *output, size_t capacity,
                                           size_t *written, opentlv_format_diagnostic_t *diag)
{
    if (!written || (!output && capacity)) {
        return ber_status(diag, OPENTLV_ERR_NULL_ARG);
    }
    const size_t width = length_width(count);
    if (!output || capacity < width) {
        return short_output(width, capacity, written, diag);
    }
    opentlv_variable_length_emit(&definite_wire, count, output, width);
    *written = width;
    return ber_status(diag, OPENTLV_OK);
}

static opentlv_result_t ber_classify(const void *context, const opentlv_tag_t *tag,
                                     opentlv_kind_t *kind)
{
    const opentlv_read_limits_t *limits = context;
    size_t width;
    const opentlv_result_t code =
        identifier_width(tag->data, tag->size, limits->max_tag_octets, &width);
    if (code != OPENTLV_OK || width != tag->size) {
        return code == OPENTLV_ERR_LIMIT ? code : OPENTLV_ERR_MALFORMED;
    }
    *kind = intrinsic_kind(tag->data[0]);
    return OPENTLV_OK;
}

static opentlv_result_t ber_header(const opentlv_read_limits_t *limits, const uint8_t *input,
                                   size_t size, opentlv_header_t *header,
                                   opentlv_format_diagnostic_t *diag)
{
    if (!size) {
        return report(diag, OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0, 1, 0);
    }
    if (!header->tag_size) {
        if ((input[0] & 0xdfu) == 0) {
            return report(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0, 0, size);
        }
        const opentlv_result_t code = opentlv_variable_identifier_resume(
            &tag_wire, input, size, limits->max_tag_octets, &header->scanned);
        if (code != OPENTLV_OK) {
            return report(diag, code, OPENTLV_DIAGNOSTIC_FIELD_TAG, 0, 0, size);
        }
        header->tag_size = header->scanned;
        header->kind = intrinsic_kind(input[0]);
    }
    const size_t tag = header->tag_size;
    const size_t available = size - tag;
    if (available && input[tag] == 0x80) {
        if (header->kind != OPENTLV_KIND_CONSTRUCTED) {
            return report(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag, 0,
                          available);
        }
        header->form = OPENTLV_FORM_INDEFINITE;
        header->length_size = 1;
        return OPENTLV_OK;
    }
    size_t width;
    const opentlv_result_t code = opentlv_variable_length_read(&definite_wire, input + tag,
                                                               available, &header->count, &width);
    if (code != OPENTLV_OK) {
        return report(diag, code, OPENTLV_DIAGNOSTIC_FIELD_LENGTH, tag,
                      code == OPENTLV_ERR_TRUNCATED ? width : 0, available);
    }
    header->length_size = width;
    return OPENTLV_OK;
}

static opentlv_result_t ber_trailer(const uint8_t *input, size_t size, size_t *width,
                                    opentlv_format_diagnostic_t *diag)
{
    if (size && input[0]) {
        *width = 0;
        return OPENTLV_OK;
    }
    if (size < 2) {
        return report(diag, OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_TRAILER, 0, 2, size);
    }
    if (input[1]) {
        return report(diag, OPENTLV_ERR_MALFORMED, OPENTLV_DIAGNOSTIC_FIELD_TRAILER, 0, 0, size);
    }
    *width = 2;
    return OPENTLV_OK;
}

/* The descriptor's complete-element callback has no scan workspace. */
static opentlv_result_t ber_decode(const void *context, const uint8_t *input, size_t size,
                                   opentlv_framing_t *framing, opentlv_format_diagnostic_t *diag)
{
    const opentlv_read_limits_t *limits = context;
    if (!limits || (!input && size)) {
        return ber_status(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (!limits->max_tag_octets) {
        return ber_status(diag, OPENTLV_ERR_INVALID_ARG);
    }
    opentlv_header_t header = {0};
    const opentlv_result_t code = ber_header(limits, input, size, &header, diag);
    if (code != OPENTLV_OK) {
        return code;
    }
    if (header.form == OPENTLV_FORM_INDEFINITE) {
        return ber_status(diag, OPENTLV_ERR_DEPTH);
    }
    const size_t prefix = header.tag_size + header.length_size;
    const size_t available = size - prefix;
    if (header.count > UINT64_MAX - prefix) {
        return report(diag, OPENTLV_ERR_OVERFLOW, OPENTLV_DIAGNOSTIC_FIELD_VALUE, prefix, 0,
                      available);
    }
    if (header.count > limits->max_value_octets) {
        return report(diag, OPENTLV_ERR_LIMIT, OPENTLV_DIAGNOSTIC_FIELD_VALUE, prefix, 0,
                      available);
    }
#if SIZE_MAX < UINT64_MAX
    if (header.count > SIZE_MAX - prefix) {
        return report(diag, OPENTLV_ERR_NATIVE_SIZE, OPENTLV_DIAGNOSTIC_FIELD_VALUE, prefix, 0,
                      available);
    }
#endif
    if (header.count > available) {
        return report(diag, OPENTLV_ERR_TRUNCATED, OPENTLV_DIAGNOSTIC_FIELD_VALUE, prefix,
                      (size_t)header.count, available);
    }
    const size_t end = prefix + (size_t)header.count;
    *framing = (opentlv_framing_t){
        end, prefix, end, 0, header.tag_size, header.tag_size, header.length_size, 1, header.kind};
    return ber_status(diag, OPENTLV_OK);
}

static opentlv_result_t ber_sizes(const opentlv_read_limits_t *limits, size_t tag_width,
                                  size_t length_width, opentlv_size_t value, size_t trailer,
                                  opentlv_measurement_t *out)
{
    const size_t overhead = length_width + trailer;
    if (value > UINT64_MAX - overhead || tag_width > UINT64_MAX - overhead - value) {
        return OPENTLV_ERR_OVERFLOW;
    }
    if (value > limits->max_value_octets) {
        return OPENTLV_ERR_LIMIT;
    }
    *out = (opentlv_measurement_t){(opentlv_size_t)tag_width + length_width, value, trailer};
    return OPENTLV_OK;
}

static opentlv_result_t ber_measure(const void *context, const opentlv_tag_t *tag,
                                    opentlv_size_t value, const opentlv_kind_t *kind,
                                    opentlv_measurement_t *out)
{
    (void)kind;
    return ber_sizes(context, tag->size, length_width(value), value, 0, out);
}

static opentlv_result_t ber_measure_indefinite(const void *context, const opentlv_tag_t *tag,
                                               opentlv_size_t value, const opentlv_kind_t *kind,
                                               opentlv_measurement_t *out)
{
    if (*kind != OPENTLV_KIND_CONSTRUCTED) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return ber_sizes(context, tag->size, 1, value, 2, out);
}

static void ber_write_prefix(const opentlv_tag_t *tag, const opentlv_measurement_t *sizes,
                             uint8_t *prefix)
{
    memcpy(prefix, tag->data, tag->size);
    if (sizes->trailer) {
        prefix[tag->size] = 0x80;
    } else {
        opentlv_variable_length_emit(&definite_wire, sizes->value, prefix + tag->size,
                                     (size_t)sizes->prefix - tag->size);
    }
}

static void ber_write_trailer(uint8_t *trailer)
{
    trailer[0] = 0;
    trailer[1] = 0;
}

static opentlv_result_t ber_emit(const void *context, const opentlv_tag_t *tag,
                                 const opentlv_kind_t *kind, const opentlv_measurement_t *sizes,
                                 uint8_t *prefix, size_t prefix_size, uint8_t *trailer,
                                 size_t trailer_size, size_t *prefix_written,
                                 size_t *trailer_written)
{
    (void)context;
    (void)kind;
    ber_write_prefix(tag, sizes, prefix);
    if (trailer_size) {
        ber_write_trailer(trailer);
    }
    *prefix_written = prefix_size;
    *trailer_written = trailer_size;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_format_init_ber(opentlv_format_t *format,
                                         const opentlv_ber_limits_t *limits)
{
    static const opentlv_format_ops_t ops = {NULL, ber_decode, ber_classify, ber_measure, ber_emit};
    const unsigned flags = OPENTLV_FORMAT_CAPABILITY_DECODE | OPENTLV_FORMAT_CAPABILITY_CLASSIFY |
                           OPENTLV_FORMAT_CAPABILITY_MEASURE | OPENTLV_FORMAT_CAPABILITY_EMIT |
                           OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ |
                           OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN;
    static const opentlv_stream_ops_t stream = {ber_header, ber_trailer, ber_measure_indefinite,
                                                ber_write_prefix, ber_write_trailer};
    if (!format || !limits) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!limits->max_tag_octets) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *format = (opentlv_format_t){&ops,    NULL,   flags, {{0}, {0, OPENTLV_BYTE_ORDER_BIG_ENDIAN}},
                                 &stream, *limits};
    return OPENTLV_OK;
}
