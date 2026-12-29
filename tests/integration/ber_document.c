// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void)
{
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_document_format_options_t options = {0};
    options.max_nodes = 2;
    options.max_depth = 1;
    options.max_size = 6;
    options.flags = OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS;
    CHECK(opentlv_format_init_ber(&options.format, &limits) == OPENTLV_OK);
    opentlv_document_builder_t *builder;
    CHECK(opentlv_document_builder_create_format(&options, &builder) == OPENTLV_OK);
    const opentlv_form_t indefinite = OPENTLV_FORM_INDEFINITE;
    const opentlv_form_t invalid = (opentlv_form_t)7;
    CHECK(opentlv_document_builder_add_source(builder, NULL, NULL) == OPENTLV_ERR_NULL_ARG);
    uint8_t tag = 0x30;
    const uint8_t primitive = 5;
    const opentlv_event_t begin = {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{&tag, 1}, {NULL, 0}}};
    const opentlv_event_t child = {OPENTLV_EVENT_KIND_ELEMENT, 1, 2, {{&primitive, 1}, {NULL, 0}}};
    const opentlv_event_t end = {OPENTLV_EVENT_KIND_END, 0, 0, {{NULL, 0}, {NULL, 0}}};
    CHECK(opentlv_document_builder_add_form(builder, &child, &indefinite, NULL) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_document_builder_add_form(builder, &begin, &invalid, NULL) ==
          OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_document_builder_add_form(builder, &begin, &indefinite, NULL) == OPENTLV_OK);
    tag = 0;
    CHECK(opentlv_document_builder_add(builder, &child) == OPENTLV_OK);
    opentlv_document_source_location_t span = {SIZE_MAX, 6};
    CHECK(opentlv_document_builder_add_form(builder, &end, NULL, &span) == OPENTLV_ERR_OVERFLOW);
    span.offset = 9;
    CHECK(opentlv_document_builder_add_form(builder, &end, NULL, &span) == OPENTLV_OK);
    opentlv_document_t *tree;
    CHECK(opentlv_document_builder_finish(builder, &tree) == OPENTLV_OK);
    opentlv_document_builder_destroy(builder);
    const opentlv_document_node_t *root;
    CHECK(opentlv_document_first_child(tree, NULL, &root) == OPENTLV_OK);
    opentlv_form_t form = OPENTLV_FORM_DEFINITE;
    CHECK(opentlv_document_node_form(tree, root, &form) == OPENTLV_OK &&
          form == OPENTLV_FORM_INDEFINITE);
    CHECK(opentlv_document_node_form(tree, NULL, &form) == OPENTLV_ERR_NULL_ARG &&
          form == OPENTLV_FORM_INDEFINITE);
    CHECK(opentlv_document_source_location(tree, root, &span) == OPENTLV_OK && span.offset == 9 &&
          span.size == 6);
    uint8_t output[6] = {0};
    size_t written;
    opentlv_write_frame_t frame;
    const opentlv_document_workspace_t work = {NULL, 0, NULL, 0, &frame, 1};
    CHECK(opentlv_document_encode_format(tree, root, NULL, &work, output, sizeof output,
                                         &written) == OPENTLV_OK);
    const uint8_t expected[] = {0x30, 0x80, 5, 0, 0, 0};
    CHECK(written == sizeof expected && memcmp(output, expected, written) == 0);
    CHECK(opentlv_document_set_form(tree, root, (opentlv_form_t)4) == OPENTLV_ERR_INVALID_ARG);
    CHECK(opentlv_document_set_form(NULL, root, form) == OPENTLV_ERR_NULL_ARG);
    CHECK(opentlv_document_set_form(tree, NULL, form) == OPENTLV_ERR_NULL_ARG);
    opentlv_document_t *other;
    CHECK(opentlv_document_create_format(&options, &other) == OPENTLV_OK);
    CHECK(opentlv_document_set_form(other, root, form) == OPENTLV_ERR_INVALID_ARG);
    opentlv_document_destroy(other);
    opentlv_document_destroy(tree);
    return 0;
}
