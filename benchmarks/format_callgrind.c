// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/tlv.h"
#include <stdlib.h>
#include <string.h>
#include <valgrind/callgrind.h>

/* Each labeled region includes one successful call. Setup and verification
 * are outside collection. Keep this probe separate from the pinned v1 catalog. */
#define MEASURE(label, call)                                                                       \
    do {                                                                                           \
        CALLGRIND_ZERO_STATS;                                                                      \
        CALLGRIND_TOGGLE_COLLECT;                                                                  \
        const opentlv_result_t code = (call);                                                      \
        CALLGRIND_TOGGLE_COLLECT;                                                                  \
        CALLGRIND_DUMP_STATS_AT(label);                                                            \
        if (code != OPENTLV_OK)                                                                    \
            return EXIT_FAILURE;                                                                   \
    } while (0)

/* A custom format with a one-byte identifier, opaque payload and a fixed
 * trailer. The caller supplies the value size for measurement and emission. */
static opentlv_result_t measure_record(const void *context, const opentlv_tag_t *tag,
                                       opentlv_size_t value, const opentlv_kind_t *kind,
                                       opentlv_measurement_t *out)
{
    (void)context;
    (void)kind;
    if (tag->size != 1)
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    *out = (opentlv_measurement_t){1, value, 1};
    return OPENTLV_OK;
}

static opentlv_result_t emit_record(const void *context, const opentlv_tag_t *tag,
                                    const opentlv_kind_t *kind, const opentlv_measurement_t *sizes,
                                    uint8_t *prefix, size_t prefix_size, uint8_t *trailer,
                                    size_t trailer_size, size_t *prefix_written,
                                    size_t *trailer_written)
{
    (void)context;
    (void)kind;
    (void)sizes;
    if (prefix_size != 1 || trailer_size != 1)
        return OPENTLV_ERR_INVALID_ARG;
    prefix[0] = tag->data[0];
    trailer[0] = 0xff;
    *prefix_written = 1;
    *trailer_written = 1;
    return OPENTLV_OK;
}

static int custom_probe(void)
{
    static const opentlv_format_ops_t ops = {NULL, NULL, NULL, measure_record, emit_record};
    const uint8_t expected[] = {0x85, 0xaa, 0xbb, 0xcc, 0xff};
    const opentlv_element_t element = {{expected, 1}, {expected + 1, 3}};
    const unsigned flags = OPENTLV_FORMAT_CAPABILITY_MEASURE | OPENTLV_FORMAT_CAPABILITY_EMIT;
    opentlv_format_t format;
    if (opentlv_format_init(&format, flags, &ops, NULL) != OPENTLV_OK)
        return EXIT_FAILURE;
    uint8_t output[sizeof expected];
    opentlv_measurement_t sizes;
    size_t written;
    MEASURE("custom/measure",
            opentlv_format_measure(&format, &element.tag, element.value.size, NULL, &sizes));
    MEASURE("custom/encode",
            opentlv_format_encode(&format, &element, NULL, output, sizeof output, &written, NULL));
    return sizes.prefix == 1 && sizes.value == 3 && sizes.trailer == 1 &&
                   written == sizeof expected && !memcmp(output, expected, sizeof expected)
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}

static int fixed_probe(void)
{
    const uint8_t input[] = {0, 0x85, 0, 3, 0xaa, 0xbb, 0xcc};
    const opentlv_fixed_format_t fixed = {{2}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_format_t format;
    if (opentlv_format_init_fixed(&format, &fixed) != OPENTLV_OK) {
        return EXIT_FAILURE;
    }
    opentlv_element_t element;
    opentlv_decoded_t decoded;
    opentlv_measurement_t sizes;
    size_t read, size, written;
    uint8_t fixed_output[sizeof input], generic_output[sizeof input];
    MEASURE("fixed/decode", opentlv_element_read(input, sizeof input, &fixed, &element, &read));
    MEASURE("generic/decode", opentlv_format_decode(&format, input, sizeof input, &decoded, NULL));
    MEASURE("fixed/measure", opentlv_fixed_format_element_size(&fixed, &element, &size));
    MEASURE("generic/measure",
            opentlv_format_measure(&format, &element.tag, element.value.size, NULL, &sizes));
    MEASURE("fixed/encode",
            opentlv_element_write(fixed_output, sizeof input, &fixed, &element, &written));
    if (written != sizeof input)
        return EXIT_FAILURE;
    MEASURE("generic/encode", opentlv_format_encode(&format, &element, NULL, generic_output,
                                                    sizeof input, &written, NULL));
    return read == sizeof input && decoded.framing.extent == read && size == read &&
                   sizes.prefix + sizes.value + sizes.trailer == size && written == size &&
                   !memcmp(input, fixed_output, size) && !memcmp(input, generic_output, size)
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}

int main(int argc, char **argv)
{
    if (argc == 1)
        return fixed_probe();
    return argc == 2 && !strcmp(argv[1], "--custom") ? custom_probe() : EXIT_FAILURE;
}
