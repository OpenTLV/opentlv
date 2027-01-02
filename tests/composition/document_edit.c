// SPDX-License-Identifier: MIT

#include <opentlv/core/formats/ber.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>
#include <stdio.h>
#include <string.h>

#ifdef TRACK_HEAP
size_t heap_calls(void);
#endif

static int check_encoding(const opentlv_document_t *tree)
{
    const uint8_t expected[] = {0x30, 4, 4, 2, 0xbb, 0xcc};
    size_t measured = 0, written = 0, planned = 0;
    opentlv_document_measure_frame_t sum;
    opentlv_write_frame_t writer;
    const opentlv_document_workspace_t work = {&sum, 1, &planned, 1, &writer, 1};
    uint8_t output[sizeof expected];
#ifdef TRACK_HEAP
    const size_t before = heap_calls();
#endif
    memset(output, 0xee, sizeof output);
    if (opentlv_document_measure_format(tree, NULL, NULL, &work, &measured) != OPENTLV_OK ||
        measured != sizeof expected ||
        opentlv_document_encode_format(tree, NULL, NULL, &work, output, 0, &written) !=
            OPENTLV_ERR_BUFFER_TOO_SHORT ||
        written != measured || output[0] != 0xee ||
        opentlv_document_encode_format(tree, NULL, NULL, &work, output, sizeof output, &written) !=
            OPENTLV_OK ||
        written != measured || memcmp(output, expected, written) != 0)
        return 1;
#ifdef TRACK_HEAP
    if (!before || heap_calls() != before)
        return 1;
#endif
    for (size_t i = 0; i < written; ++i)
        printf("%02x", output[i]);
    putchar('\n');
    return 0;
}

int main(void)
{
    const uint8_t input[] = {0x30, 0x80, 4, 1, 0xaa, 0, 0};
    const uint8_t tag = 4, payload[] = {0xbb, 0xcc};
    const opentlv_element_t replacement = {{&tag, 1}, {payload, sizeof payload}};
    opentlv_document_format_options_t options = {0};
    options.max_nodes = 4;
    options.max_depth = 1;
    options.max_size = 32;
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_read_frame_t reader;
    opentlv_document_t *tree = NULL;
    if (opentlv_format_init_ber(&options.format, &limits) != OPENTLV_OK ||
        opentlv_document_parse_format(&options, input, sizeof input, &reader, 1, &tree) !=
            OPENTLV_OK)
        return 1;

    const opentlv_document_node_t *root = NULL, *child = NULL;
    int status = 1;
    if (opentlv_document_first_child(tree, NULL, &root) == OPENTLV_OK && root &&
        opentlv_document_first_child(tree, root, &child) == OPENTLV_OK && child &&
        opentlv_document_replace(tree, child, &replacement, NULL) == OPENTLV_OK &&
        opentlv_document_set_form(tree, root, OPENTLV_FORM_DEFINITE) == OPENTLV_OK) {
        status = check_encoding(tree);
    }
    opentlv_document_destroy(tree);
    return status;
}
