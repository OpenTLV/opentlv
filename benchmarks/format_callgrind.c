// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/tlv.h"
#include <stdlib.h>
#include <string.h>
#include <valgrind/callgrind.h>

/* Each labeled region includes one successful call. Setup and verification
 * are outside collection. Keep this probe separate from the pinned v1 catalog. */
#define MEASURE(label, call)                                                                       \
    do {                                                                                           \
        CALLGRIND_ZERO_STATS;                                                                      \
        CALLGRIND_TOGGLE_COLLECT;                                                                  \
        const opentlv_result_t code = (call);                                                      \
        CALLGRIND_TOGGLE_COLLECT;                                                                  \
        CALLGRIND_DUMP_STATS_AT(label);                                                            \
        if (code != OPENTLV_OK)                                                                    \
            return EXIT_FAILURE;                                                                   \
    } while (0)

int main(void)
{
    const uint8_t input[] = {0, 0x85, 0, 3, 0xaa, 0xbb, 0xcc};
    const opentlv_fixed_format_t fixed = {{2}, {2, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_format_t format;
    if (opentlv_format_init_fixed(&format, &fixed) != OPENTLV_OK) {
        return EXIT_FAILURE;
    }
    opentlv_element_t element;
    opentlv_decoded_t decoded;
    opentlv_measurement_t sizes;
    size_t read, size, written;
    uint8_t fixed_output[sizeof input], generic_output[sizeof input];
    MEASURE("fixed/decode", opentlv_element_read(input, sizeof input, &fixed, &element, &read));
    MEASURE("generic/decode", opentlv_format_decode(&format, input, sizeof input, &decoded, NULL));
    MEASURE("fixed/measure", opentlv_fixed_format_element_size(&fixed, &element, &size));
    MEASURE("generic/measure",
            opentlv_format_measure(&format, &element.tag, element.value.size, NULL, &sizes));
    MEASURE("fixed/encode",
            opentlv_element_write(fixed_output, sizeof input, &fixed, &element, &written));
    if (written != sizeof input)
        return EXIT_FAILURE;
    MEASURE("generic/encode", opentlv_format_encode(&format, &element, NULL, generic_output,
                                                    sizeof input, &written, NULL));
    return read == sizeof input && decoded.framing.extent == read && size == read &&
                   sizes.prefix + sizes.value + sizes.trailer == size && written == size &&
                   !memcmp(input, fixed_output, size) && !memcmp(input, generic_output, size)
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}
