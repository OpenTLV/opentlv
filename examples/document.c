// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>

#include <stdio.h>
#include <stdlib.h>

static opentlv_result_t primitive(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    (void)tag;
    *kind = OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int main(void)
{
    /* Two occurrences of tag 01 followed by tag 02. Primitive roots need no frames. */
    const uint8_t input[] = {0x01, 1, 0xAA, 0x01, 1, 0xBB, 0x02, 0};
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {primitive, NULL}, NULL, 0, 3, sizeof input, 0};
    opentlv_document_t *document = NULL;
    opentlv_result_t result =
        opentlv_document_parse(&options, input, sizeof input, NULL, 0, &document);

    const opentlv_document_node_t *first = NULL, *second = NULL;
    if (result == OPENTLV_OK) {
        result = opentlv_document_first_child(document, NULL, &first);
    }
    if (result == OPENTLV_OK && first != NULL) {
        result = opentlv_document_next_sibling(document, first, &second);
    }
    if (result == OPENTLV_OK && second != NULL) {
        /* Erasing this occurrence invalidates second. The first occurrence survives. */
        result = opentlv_document_erase(document, second);
    }

    uint8_t output[sizeof input];
    size_t written = 0;
    if (result == OPENTLV_OK) {
        result = opentlv_document_encode(document, NULL, &options.format, output, sizeof output,
                                         NULL, 0, &written);
    }
    opentlv_document_destroy(document);
    if (result != OPENTLV_OK) {
        fprintf(stderr, "%s\n", opentlv_result_string(result));
        return EXIT_FAILURE;
    }
    for (size_t i = 0; i < written; ++i) {
        printf("%s%02X", i == 0 ? "" : " ", (unsigned)output[i]);
    }
    putchar('\n');
    return EXIT_SUCCESS;
}
