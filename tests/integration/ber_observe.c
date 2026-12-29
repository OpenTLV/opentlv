// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

/* Standalone observer for check_ber_reference.py. Print each physical header,
 * including scoped EOC, using offset, depth, header width and content length. */
#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    static uint8_t input[66000];
    if (argc != 2) {
        return 2;
    }
#ifdef _MSC_VER
    FILE *file;
    if (fopen_s(&file, argv[1], "rb") != 0) {
        return 2;
    }
#else
    FILE *file = fopen(argv[1], "rb");
#endif
    if (!file) {
        return 2;
    }
    const size_t size = fread(input, 1, sizeof input, file);
    const int complete = feof(file) && !ferror(file);
    fclose(file);
    opentlv_format_t format;
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_format_tree_reader_t reader;
    opentlv_read_frame_t frames[32];
    if (!complete || opentlv_format_init_ber(&format, &limits) != OPENTLV_OK ||
        opentlv_format_tree_reader_init(&reader, input, size, &format, NULL, frames, 32) !=
            OPENTLV_OK) {
        return 2;
    }
    opentlv_event_t event;
    opentlv_result_t code;
    while ((code = opentlv_format_tree_reader_next(&reader, &event, NULL)) == OPENTLV_OK) {
        const opentlv_decoded_t *item = &reader.observation;
        const opentlv_framing_t *framing = &item->framing;
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            if (item->form == OPENTLV_FORM_INDEFINITE) {
                printf("%zu %zu 2 0 eoc\n", event.offset + framing->value_end, event.depth + 1);
            }
        } else {
            printf("%zu %zu %zu ", event.offset, event.depth, framing->value_begin);
            if (item->form == OPENTLV_FORM_INDEFINITE) {
                printf("inf");
            } else {
                printf("%zu", framing->value_end - framing->value_begin);
            }
            puts(event.kind == OPENTLV_EVENT_KIND_BEGIN ? " cons" : " prim");
        }
    }
    if (code == OPENTLV_END) {
        return 0;
    }
    return code == OPENTLV_ERR_MALFORMED || code == OPENTLV_ERR_TRUNCATED ||
                   code == OPENTLV_ERR_NESTING
               ? 1
               : 2;
}
