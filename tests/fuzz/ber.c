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
    opentlv_format_t ber;
    CHECK(opentlv_format_init_ber(&ber) == OPENTLV_OK);
    opentlv_format_reader_t flat;
    CHECK(opentlv_format_reader_init(&flat, input, size, &ber) == OPENTLV_OK);
    opentlv_decoded_t item;
    opentlv_format_diagnostic_t diag;
    opentlv_result_t code;
    size_t start = 0;
    while ((code = opentlv_format_reader_next(&flat, &item, &diag)) == OPENTLV_OK) {
        size_t written;
        CHECK(opentlv_format_encode(&ber, &item.element, &item.framing.kind, output, sizeof output,
                                    &written, NULL) == OPENTLV_OK);
        CHECK(flat.pos > start && flat.pos <= size && written == flat.pos - start);
        CHECK(memcmp(output, input + start, written) == 0);
        start = flat.pos;
    }
    CHECK(code == OPENTLV_END || code == OPENTLV_ERR_TRUNCATED || code == OPENTLV_ERR_MALFORMED);
    CHECK(flat.pos == start && diag.result == code);

    opentlv_read_frame_t reads[8];
    opentlv_write_frame_t writes[8];
    opentlv_format_tree_reader_t reader;
    opentlv_format_tree_writer_t writer;
    CHECK(opentlv_format_tree_reader_init(&reader, input, size, &ber, NULL, reads, 8) ==
          OPENTLV_OK);
    CHECK(opentlv_format_tree_writer_init(&writer, output, size, &ber, NULL, writes, 8) ==
          OPENTLV_OK);
    opentlv_event_t event;
    while ((code = opentlv_format_tree_reader_next(&reader, &event, &diag)) == OPENTLV_OK) {
        const opentlv_size_t *budget =
            event.kind == OPENTLV_EVENT_KIND_BEGIN ? &event.element.value.size : NULL;
        CHECK(opentlv_format_tree_writer_write(&writer, &event, budget, NULL) == OPENTLV_OK);
    }
    if (code == OPENTLV_END) {
        CHECK(opentlv_format_tree_writer_finish(&writer) == OPENTLV_OK);
        CHECK(writer.output.pos == size && (!size || memcmp(output, input, size) == 0));
    } else {
        CHECK(code == OPENTLV_ERR_TRUNCATED || code == OPENTLV_ERR_MALFORMED ||
              code == OPENTLV_ERR_NESTING || code == OPENTLV_ERR_DEPTH);
        CHECK(diag.result == code && diag.offset <= size);
    }
    return 0;
}
