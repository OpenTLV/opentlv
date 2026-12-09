// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/tlv.h>

#include <stdio.h>
#include <stdlib.h>

/* Tag 20 is constructed. Every other tag is primitive. */
static opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    *kind = tag->data[0] == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

static void print_event(const opentlv_event_t *event, int first)
{
    static const char *const names[] = {"", "begin", "element", "end"};
    printf("%s%s %02X", first ? "" : ", ", names[event->kind],
           (unsigned)event->element.tag.data[0]);
    if (event->kind == OPENTLV_EVENT_KIND_ELEMENT) {
        for (size_t i = 0; i < (size_t)event->element.value.size; ++i) {
            printf(" %02X", (unsigned)event->element.value.data[i]);
        }
    }
}

int main(void)
{
    const opentlv_fixed_format_t format = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_classifier_t classifier = {classify, NULL};
    const uint8_t record = 0x20, name = 0x01, flag = 0x02, value = 0xAA;
    const opentlv_event_t events[] = {
        {.kind = OPENTLV_EVENT_KIND_BEGIN, .element.tag = {&record, 1}},
        {.kind = OPENTLV_EVENT_KIND_ELEMENT, .element = {{&name, 1}, {&value, 1}}},
        {.kind = OPENTLV_EVENT_KIND_ELEMENT, .element.tag = {&flag, 1}},
        {.kind = OPENTLV_EVENT_KIND_END},
    };

    /* One frame is enough for a single level of nesting. */
    uint8_t wire[16];
    opentlv_frame_t write_frames[1], read_frames[1];
    opentlv_tree_writer_t writer;
    opentlv_result_t result =
        opentlv_tree_writer_init(&writer, wire, sizeof wire, &format, &classifier, write_frames, 1);
    for (size_t i = 0; result == OPENTLV_OK && i < sizeof events / sizeof events[0]; ++i) {
        result = opentlv_tree_writer_write(&writer, &events[i]);
    }
    if (result == OPENTLV_OK) {
        result = opentlv_tree_writer_finish(&writer);
    }
    if (result != OPENTLV_OK) {
        fprintf(stderr, "could not write the record (%s)\n", opentlv_result_string(result));
        return EXIT_FAILURE;
    }

    opentlv_tree_reader_t reader;
    result =
        opentlv_tree_reader_init(&reader, wire, writer.pos, &format, &classifier, read_frames, 1);
    opentlv_event_t event;
    for (int first = 1;
         result == OPENTLV_OK && (result = opentlv_tree_reader_next(&reader, &event)) == OPENTLV_OK;
         first = 0) {
        print_event(&event, first);
    }
    putchar('\n');
    if (result != OPENTLV_END) {
        fprintf(stderr, "could not read the record (%s)\n", opentlv_result_string(result));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
