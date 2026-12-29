// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>
#include <string.h>

int main(void)
{
    const uint8_t input[] = {0x42, 0x81, 0x00, 0xdf, 0x81, 0x00, 0x01, 0xaa};
    const uint8_t expected[] = {0x42, 0x00, 0xdf, 0x81, 0x00, 0x01, 0xaa};
    uint8_t output[sizeof expected];
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    opentlv_format_t ber;
    opentlv_format_reader_t reader;
    opentlv_format_writer_t writer;
    if (opentlv_format_init_ber(&ber, &limits) != OPENTLV_OK ||
        opentlv_format_reader_init(&reader, input, sizeof input, &ber) != OPENTLV_OK ||
        opentlv_format_writer_init(&writer, output, sizeof output, &ber) != OPENTLV_OK) {
        return 1;
    }
    opentlv_decoded_t item;
    opentlv_result_t code;
    while ((code = opentlv_format_reader_next(&reader, &item, NULL)) == OPENTLV_OK) {
        if (opentlv_format_writer_write(&writer, &item.element, NULL) != OPENTLV_OK) {
            return 1;
        }
    }
    return code != OPENTLV_END || writer.pos != sizeof expected ||
           memcmp(expected, output, sizeof expected);
}
