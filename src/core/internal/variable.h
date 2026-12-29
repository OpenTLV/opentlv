// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_INTERNAL_VARIABLE_H
#define OPENTLV_CORE_INTERNAL_VARIABLE_H

#include "opentlv/core/size.h"

/* Internal wire settings. Digits occupy contiguous low bits, most significant
 * group first. The format interprets the remaining bits of the identifier prefix. */
typedef struct {
    uint8_t escape;
    uint8_t continuation;
    unsigned digit_bits;
} opentlv_variable_identifier_t;

typedef struct {
    uint8_t long_form;
    uint8_t max_count_octets;
} opentlv_variable_length_t;

/* Scan a nonempty prefix without converting its number. On truncation, width
 * records how many octets were examined. */
static inline opentlv_result_t
opentlv_variable_identifier_resume(const opentlv_variable_identifier_t *field, const uint8_t *input,
                                   size_t size, size_t limit, size_t *scanned)
{
    if (!*scanned) {
        *scanned = 1;
    }
    if ((input[0] & field->escape) != field->escape) {
        return OPENTLV_OK;
    }
    for (;;) {
        if (*scanned == limit) {
            return OPENTLV_ERR_LIMIT;
        }
        if (*scanned == size) {
            return OPENTLV_ERR_TRUNCATED;
        }
        const uint8_t digit = input[*scanned];
        if (*scanned == 1 && (digit < field->escape || digit == field->continuation)) {
            return OPENTLV_ERR_MALFORMED;
        }
        ++*scanned;
        if (!(digit & field->continuation)) {
            return OPENTLV_OK;
        }
    }
}

static inline opentlv_result_t
opentlv_variable_identifier_width(const opentlv_variable_identifier_t *field, const uint8_t *input,
                                  size_t size, size_t limit, size_t *width)
{
    *width = 0;
    return opentlv_variable_identifier_resume(field, input, size, limit, width);
}

static inline opentlv_result_t opentlv_variable_read_groups(const uint8_t *input, size_t width,
                                                            unsigned bits, uint64_t *out)
{
    const unsigned mask = (1u << bits) - 1;
    uint64_t value = 0;
    for (size_t i = 0; i < width; ++i) {
        if (value > (UINT64_MAX >> bits)) {
            return OPENTLV_ERR_OVERFLOW;
        }
        value = (value << bits) | (input[i] & mask);
    }
    *out = value;
    return OPENTLV_OK;
}

/* First octet alone below the threshold, otherwise a prefix and one or more digits. */
static inline size_t opentlv_variable_width(uint64_t value, uint8_t threshold, unsigned bits)
{
    size_t width = 1;
    if (value >= threshold) {
        do {
            ++width;
            value >>= bits;
        } while (value);
    }
    return width;
}

/* Emit into the already measured suffix. Length octets use continuation zero. */
static inline void opentlv_variable_write_groups(uint64_t value, uint8_t *output, size_t width,
                                                 unsigned bits, uint8_t continuation)
{
    const unsigned mask = (1u << bits) - 1;
    uint8_t flag = 0;
    while (width) {
        output[--width] = (uint8_t)((value & mask) | flag);
        value >>= bits;
        flag = continuation;
    }
}

/* Width is the announced field size on truncation. Publish count only on success. */
static inline opentlv_result_t opentlv_variable_length_read(const opentlv_variable_length_t *field,
                                                            const uint8_t *input, size_t size,
                                                            uint64_t *count, size_t *width)
{
    *width = 1;
    if (!size) {
        return OPENTLV_ERR_TRUNCATED;
    }
    if (input[0] < field->long_form) {
        *count = input[0];
        return OPENTLV_OK;
    }
    const size_t octets = (size_t)(input[0] - field->long_form);
    if (!octets || octets > field->max_count_octets) {
        return OPENTLV_ERR_MALFORMED;
    }
    *width += octets;
    if (size < *width) {
        return OPENTLV_ERR_TRUNCATED;
    }
    uint64_t value;
    const opentlv_result_t code = opentlv_variable_read_groups(input + 1, octets, 8, &value);
    if (code != OPENTLV_OK) {
        return code;
    }
    *count = value;
    return OPENTLV_OK;
}

static inline void opentlv_variable_length_emit(const opentlv_variable_length_t *field,
                                                uint64_t count, uint8_t *output, size_t width)
{
    output[0] = width == 1 ? (uint8_t)count : (uint8_t)(field->long_form + width - 1);
    opentlv_variable_write_groups(count, output + 1, width - 1, 8, 0);
}

#endif /* OPENTLV_CORE_INTERNAL_VARIABLE_H */
