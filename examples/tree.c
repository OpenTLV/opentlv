// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/tlv.h>

#include <stdio.h>
#include <stdlib.h>

/* Tag 20 is constructed. Every other tag is primitive. */
static tlv_result_t classify(void *context, const tlv_tag_t *tag, tlv_kind_t *kind)
{
    (void)context;
    *kind = tag->data[0] == 0x20 ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE;
    return TLV_OK;
}

static void print_event(const tlv_event_t *event, int first)
{
    static const char *const names[] = {"", "begin", "element", "end"};
    printf("%s%s %02X", first ? "" : ", ", names[event->kind],
           (unsigned)event->element.tag.data[0]);
    if (event->kind == TLV_EVENT_ELEMENT) {
        for (size_t i = 0; i < (size_t)event->element.value.size; ++i) {
            printf(" %02X", (unsigned)event->element.value.data[i]);
        }
    }
}

int main(void)
{
    const tlv_fixed_format_t format = {{1}, {1, TLV_BYTE_ORDER_BIG_ENDIAN}};
    const tlv_classifier_t classifier = {classify, NULL};
    const uint8_t record = 0x20, name = 0x01, flag = 0x02, value = 0xAA;
    const tlv_event_t events[] = {
        {.kind = TLV_EVENT_BEGIN, .element.tag = {&record, 1}},
        {.kind = TLV_EVENT_ELEMENT, .element = {{&name, 1}, {&value, 1}}},
        {.kind = TLV_EVENT_ELEMENT, .element.tag = {&flag, 1}},
        {.kind = TLV_EVENT_END},
    };

    /* One frame is enough for a single level of nesting. */
    uint8_t wire[16];
    tlv_frame_t write_frames[1], read_frames[1];
    tlv_tree_writer_t writer;
    tlv_result_t result =
        tlv_tree_writer_init(&writer, wire, sizeof wire, &format, &classifier, write_frames, 1);
    for (size_t i = 0; result == TLV_OK && i < sizeof events / sizeof events[0]; ++i) {
        result = tlv_tree_writer_write(&writer, &events[i]);
    }
    if (result == TLV_OK) {
        result = tlv_tree_writer_finish(&writer);
    }
    if (result != TLV_OK) {
        fprintf(stderr, "could not write the record (%s)\n", tlv_result_string(result));
        return EXIT_FAILURE;
    }

    tlv_tree_reader_t reader;
    result = tlv_tree_reader_init(&reader, wire, writer.pos, &format, &classifier, read_frames, 1);
    tlv_event_t event;
    for (int first = 1;
         result == TLV_OK && (result = tlv_tree_reader_next(&reader, &event)) == TLV_OK;
         first = 0) {
        print_event(&event, first);
    }
    putchar('\n');
    if (result != TLV_END) {
        fprintf(stderr, "could not read the record (%s)\n", tlv_result_string(result));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
