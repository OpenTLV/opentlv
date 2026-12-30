// SPDX-License-Identifier: MIT

#include <opentlv/core/format.h>
#ifdef TEST_BER
#include <opentlv/core/formats/ber.h>
#endif
#include <stdio.h>
#include <string.h>

int main(void)
{
    const uint8_t expected[] = {4, 1, 0xab};
    opentlv_format_t format;
#ifdef TEST_BER
    const uint8_t input[] = {4, 0x81, 1, 0xab};
    const opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    if (opentlv_format_init_ber(&format, &limits) != OPENTLV_OK)
        return 1;
#else
    const uint8_t input[] = {4, 1, 0xab};
    const opentlv_fixed_format_t fixed = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    if (opentlv_format_init_fixed(&format, &fixed) != OPENTLV_OK)
        return 1;
#endif
    opentlv_decoded_t item;
    opentlv_format_diagnostic_t diag = {0};
    opentlv_result_t code = opentlv_format_decode(&format, input, sizeof input - 1, &item, &diag);
    if (code != OPENTLV_ERR_TRUNCATED || diag.result != code ||
        diag.field != OPENTLV_DIAGNOSTIC_FIELD_VALUE || !diag.has_offset ||
        diag.offset != sizeof input - 1 || !diag.has_required || diag.required != 1 ||
        !diag.has_available || diag.available != 0)
        return 1;
    printf("truncated %d field %d offset %d:%zu required %d:%llu available %d:%llu\n", (int)code,
           (int)diag.field, diag.has_offset, diag.offset, diag.has_required,
           (unsigned long long)diag.required, diag.has_available,
           (unsigned long long)diag.available);
    if (opentlv_format_decode(&format, input, sizeof input, &item, NULL) != OPENTLV_OK ||
        item.framing.extent != sizeof input || item.element.value.size != 1)
        return 1;
    uint8_t output[sizeof expected] = {0};
    size_t written = 0;
    code = opentlv_format_encode(&format, &item.element, NULL, output, 0, &written, &diag);
    if (code != OPENTLV_ERR_BUFFER_TOO_SHORT || written != sizeof expected ||
        diag.required != sizeof expected || diag.available != 0)
        return 1;
    if (opentlv_format_encode(&format, &item.element, NULL, output, sizeof output, &written,
                              NULL) != OPENTLV_OK ||
        written != sizeof expected || memcmp(output, expected, written))
        return 1;
    printf("encoded %02x %02x %02x\n", output[0], output[1], output[2]);
    return 0;
}
