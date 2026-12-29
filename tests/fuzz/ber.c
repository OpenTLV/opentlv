// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "check.h"
#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *input, size_t size)
{
    uint8_t output[1024];
    if (size > sizeof output) {
        return 0;
    }
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_format_t ber;
    CHECK(opentlv_format_init_ber(&ber, &limits) == OPENTLV_OK);
    opentlv_read_frame_t reads[8];
    opentlv_format_reader_t flat;
    CHECK(opentlv_format_reader_init_workspace(&flat, input, size, &ber, reads, 8) == OPENTLV_OK);
    opentlv_decoded_t item;
    opentlv_format_diagnostic_t diag;
    opentlv_result_t code;
    size_t start = 0;
    while ((code = opentlv_format_reader_next(&flat, &item, &diag)) == OPENTLV_OK) {
        size_t written;
        opentlv_read_frame_t scratch[8];
        opentlv_size_t total = 0;
        const opentlv_result_t checked = opentlv_format_measure_checked(
            &ber, &item.element, &item.framing.kind, NULL, scratch, 8, &total, NULL);
        const opentlv_result_t encoded =
            opentlv_format_encode_form(&ber, &item.element, &item.framing.kind, NULL, scratch, 8,
                                       output, sizeof output, &written, NULL);
        CHECK(encoded == checked);
        CHECK(flat.pos > start && flat.pos <= size && flat.pos - start == item.framing.extent);
        start = flat.pos;
        if (checked != OPENTLV_OK) {
            continue;
        }
        CHECK(total == written);
        opentlv_decoded_t normalized;
        CHECK(opentlv_format_decode(&ber, output, written, &normalized, NULL) == OPENTLV_OK);
        CHECK(normalized.element.value.size == item.element.value.size);
        CHECK(memcmp(normalized.element.value.data, item.element.value.data,
                     (size_t)item.element.value.size) == 0);
    }
    CHECK(flat.pos == start && diag.result == code);

    opentlv_format_tree_reader_t reader;
    CHECK(opentlv_format_tree_reader_init(&reader, input, size, &ber, NULL, reads, 8) ==
          OPENTLV_OK);
    opentlv_event_t event;
    size_t events = 0;
    while ((code = opentlv_format_tree_reader_next(&reader, &event, &diag)) == OPENTLV_OK) {
        CHECK(reader.input.pos <= size && event.offset <= reader.input.pos);
        CHECK(++events <= size);
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            CHECK(reader.observation.framing.extent == reader.input.pos - event.offset);
        }
    }
    CHECK(diag.result == code && diag.offset <= size);
    return 0;
}
