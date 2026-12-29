// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            return EXIT_FAILURE;                                                                   \
        }                                                                                          \
    } while (0)

int main(void)
{
    opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    const opentlv_ber_class_t cls = OPENTLV_BER_CLASS_CONTEXT_SPECIFIC;
    const opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
    const uint8_t bytes[] = {0x9f, 0x81, 0x00, 0x82, 0x00, 0x80};
    opentlv_ber_identifier_t id;
    opentlv_format_diagnostic_t diag;
    uint64_t count = 0;
    size_t width = 0;
    uint8_t output[5] = {0};
    CHECK(opentlv_ber_identifier_read(&limits, bytes, sizeof bytes, &id, &diag) == OPENTLV_OK);
    CHECK(id.raw.data == bytes && id.raw.size == 3 && id.tag_class == cls && id.kind == kind);
    CHECK(opentlv_ber_identifier_number(&limits, id.raw, &count, NULL) == OPENTLV_OK &&
          count == 128);
    CHECK(opentlv_ber_identifier_measure(&limits, cls, kind, count, &width) == OPENTLV_OK &&
          width == 3);
    CHECK(opentlv_ber_identifier_encode(&limits, cls, kind, count, output, sizeof output, &width,
                                        NULL) == OPENTLV_OK);
    CHECK(width == 3 && memcmp(output, bytes, width) == 0);
    CHECK(opentlv_ber_length_read(bytes + 3, 3, &count, &width, &diag) == OPENTLV_OK);
    CHECK(count == 128 && width == 3);
    CHECK(opentlv_ber_length_measure(count, &width) == OPENTLV_OK && width == 2);
    CHECK(opentlv_ber_length_encode(count, output + 3, 2, &width, &diag) == OPENTLV_OK);
    CHECK(width == 2 && output[3] == 0x81 && output[4] == 0x80);

    width = 51;
    CHECK(opentlv_ber_identifier_read(NULL, bytes, 1, &id, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_read(&limits, bytes, 1, NULL, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_read(&limits, NULL, 1, &id, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_read(&limits, NULL, 0, &id, &diag) == OPENTLV_ERR_TRUNCATED);
    CHECK(diag.has_required && diag.required == 1 && diag.available == 0);
    CHECK(opentlv_ber_identifier_number(&limits, id.raw, NULL, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_measure(NULL, cls, kind, 5, &width) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_measure(&limits, cls, kind, 5, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_measure(&limits, (opentlv_ber_class_t)4, kind, 5, &width) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_ber_identifier_measure(&limits, cls, (opentlv_kind_t)7, 5, &width) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_ber_identifier_encode(&limits, cls, kind, 5, output, 0, NULL, NULL) ==
          OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_identifier_encode(&limits, cls, kind, 5, NULL, 1, &width, NULL) ==
          OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_length_read(bytes, 1, NULL, &width, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_length_read(bytes, 1, &count, NULL, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_length_read(NULL, 1, &count, &width, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_length_read(NULL, 0, &count, &width, &diag) == OPENTLV_ERR_TRUNCATED);
    CHECK(diag.has_required && diag.required == 1 && diag.available == 0);
    CHECK(opentlv_ber_length_measure(0, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_length_encode(0, output, 1, NULL, NULL) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_ber_length_encode(0, NULL, 1, &width, NULL) == OPENTLV_ERR_NULL_ARG);
    limits.max_tag_octets = 0;
    CHECK(opentlv_ber_identifier_number(&limits, id.raw, &count, &diag) == OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_ber_identifier_encode(&limits, cls, kind, 1, NULL, 0, &width, &diag) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(diag.result == OPENTLV_ERR_INVALID_ARG && !diag.has_offset && !diag.has_required &&
          !diag.has_available);
    CHECK(width == 51 && count == 128 && id.raw.data == bytes && id.raw.size == 3);
    CHECK(memcmp(output, bytes, 3) == 0 && output[3] == 0x81 && output[4] == 0x80);
    limits = opentlv_ber_default_limits();
    CHECK(opentlv_ber_identifier_encode(&limits, cls, kind, UINT64_MAX, NULL, 0, &width, &diag) ==
          OPENTLV_ERR_BUFFER_TOO_SHORT);
    CHECK(width == 11 && diag.has_required && diag.required == 11 && diag.available == 0);
    CHECK(opentlv_ber_length_encode(UINT64_MAX, NULL, 0, &width, &diag) ==
          OPENTLV_ERR_BUFFER_TOO_SHORT);
    CHECK(width == 9 && diag.has_required && diag.required == 9 && diag.available == 0);
    const uint8_t large_count[] = {0x85, 1, 0, 0, 0, 0};
    CHECK(opentlv_ber_length_read(large_count, sizeof large_count, &count, &width, &diag) ==
          OPENTLV_OK);
    CHECK(count == (UINT64_C(1) << 32) && width == sizeof large_count);
    opentlv_format_t ber;
    CHECK(opentlv_format_init_ber(&ber, &limits) == OPENTLV_OK);
    const opentlv_form_t bad_form = (opentlv_form_t)2;
    opentlv_measurement_t sizes;
    const opentlv_element_t empty = {{bytes, 3}, {NULL, 0}};
    CHECK(opentlv_format_measure_form(&ber, &empty.tag, 0, NULL, &bad_form, &sizes) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_format_measure_checked(&ber, &empty, NULL, &bad_form, NULL, 0, &count, &diag) ==
          OPENTLV_ERR_INVALID_ARG);
    return EXIT_SUCCESS;
}
