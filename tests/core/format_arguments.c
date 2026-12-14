// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/format.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            return EXIT_FAILURE;                                                                   \
        }                                                                                          \
    } while (0)

static opentlv_result_t classify(const void *context, const opentlv_tag_t *tag, opentlv_kind_t *out)
{
    (void)context;
    (void)tag;
    *out = OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

static opentlv_result_t decode(const void *context, const uint8_t *input, size_t size,
                               opentlv_framing_t *out, opentlv_format_diagnostic_t *diag)
{
    (void)context;
    (void)input;
    (void)size;
    (void)diag;
    *out = (opentlv_framing_t){1, 1, 1, 0, 1, 0, 0, 1, (opentlv_kind_t)10};
    return OPENTLV_OK;
}

int main(void)
{
    const opentlv_fixed_format_t fixed = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_format_t format;
    CHECK(opentlv_format_init_fixed(&format, &fixed) == OPENTLV_OK);
    CHECK(opentlv_format_init(NULL, format.capabilities, format.ops, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_init(&format, format.capabilities, format.ops, NULL) ==
          OPENTLV_ERR_INVALID_ARG);
    const uint8_t byte = 0;
    uint8_t output[2] = {0xaa, 0xbb};
    size_t written = 91;
    opentlv_element_t element = {{&byte, 1}, {NULL, 0}};
    opentlv_format_diagnostic_t diag;
    CHECK(opentlv_format_encode(&format, NULL, NULL, output, 2, &written, NULL) ==
          OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_encode(&format, &element, NULL, output, 2, NULL, NULL) ==
          OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_encode(&format, &element, NULL, NULL, 2, &written, &diag) ==
          OPENTLV_ERR_NULL_ARG);
    CHECK(diag.result == OPENTLV_ERR_NULL_ARG && diag.field == OPENTLV_DIAGNOSTIC_FIELD_NONE);
    CHECK(written == 91 && output[0] == 0xaa && output[1] == 0xbb);
    CHECK(opentlv_format_encode(&format, &element, NULL, NULL, 0, &written, &diag) ==
          OPENTLV_ERR_BUFFER_TOO_SHORT);
    CHECK(written == 2 && diag.required == 2 && diag.available == 0);
    CHECK(opentlv_format_encode(&format, &element, NULL, output, 2, &written, &diag) == OPENTLV_OK);
    CHECK(written == 2 && output[0] == 0 && output[1] == 0 && diag.result == OPENTLV_OK);

    opentlv_decoded_t item;
    CHECK(opentlv_format_decode(NULL, &byte, 1, &item, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_decode(&format, &byte, 1, &item, NULL) == OPENTLV_ERR_TRUNCATED);
    opentlv_measurement_t sizes = {6, 7, 8};
    CHECK(opentlv_format_measure(&format, NULL, 0, NULL, &sizes) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_measure(&format, &element.tag, 0, NULL, NULL) == OPENTLV_ERR_NULL_ARG);
    const opentlv_kind_t invalid_kind = (opentlv_kind_t)10;
    CHECK(opentlv_format_measure(&format, &element.tag, 0, &invalid_kind, &sizes) ==
          OPENTLV_ERR_INVALID_ARG);
    element.tag.size = 2;
    CHECK(opentlv_format_measure(&format, &element.tag, 0, NULL, &sizes) ==
          OPENTLV_ERR_INVALID_TAG_SIZE);
    opentlv_kind_t role = OPENTLV_KIND_CONSTRUCTED;
    CHECK(opentlv_format_classify(&format, &element.tag, &role) == OPENTLV_ERR_UNSUPPORTED);
    element.tag.data = NULL;
    CHECK(opentlv_format_encode(&format, &element, NULL, output, 2, &written, NULL) ==
          OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_measure(&format, &element.tag, 0, NULL, &sizes) == OPENTLV_ERR_NULL_ARG);
    element.tag.size = 0;
    CHECK(opentlv_format_encode(&format, &element, NULL, output, 2, &written, NULL) ==
          OPENTLV_ERR_INVALID_TAG_SIZE);
    CHECK(opentlv_format_measure(&format, &element.tag, 0, NULL, &sizes) ==
          OPENTLV_ERR_INVALID_TAG_SIZE);
    CHECK(sizes.prefix == 6 && sizes.value == 7 && sizes.trailer == 8);

    const unsigned flags = OPENTLV_FORMAT_CAPABILITY_DECODE | OPENTLV_FORMAT_CAPABILITY_CLASSIFY;
    const opentlv_format_ops_t ops = {NULL, decode, classify, NULL, NULL};
    CHECK(opentlv_format_init(&format, flags, &ops, NULL) == OPENTLV_OK);
    CHECK(opentlv_format_init(&format, flags & ~OPENTLV_FORMAT_CAPABILITY_CLASSIFY, &ops, NULL) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_format_init(&format, flags | OPENTLV_FORMAT_CAPABILITY_MEASURE, &ops, NULL) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_format_init(&format, flags | OPENTLV_FORMAT_CAPABILITY_EMIT, &ops, NULL) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_format_decode(&format, &byte, 1, &item, NULL) == OPENTLV_ERR_CALLBACK);
    CHECK(opentlv_format_classify(&format, NULL, &role) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_classify(&format, &element.tag, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_format_classify(&format, &element.tag, &role) == OPENTLV_ERR_INVALID_TAG_SIZE);
    element.tag.size = 1;
    CHECK(opentlv_format_classify(&format, &element.tag, &role) == OPENTLV_ERR_NULL_ARG);
    CHECK(role == OPENTLV_KIND_CONSTRUCTED);
    element.tag.data = &byte;
    CHECK(opentlv_format_measure(&format, &element.tag, 0, NULL, &sizes) ==
          OPENTLV_ERR_UNSUPPORTED);
    return EXIT_SUCCESS;
}
