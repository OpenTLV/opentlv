#ifdef _WIN32
/* Compile the OpenTLV headers after the Windows platform macros, including
 * min and max, which consumers get unless they define NOMINMAX. */
#include <windows.h>
#endif
#include <opentlv/tlv.h>

#include <stdlib.h>
#include <string.h>

int main(void)
{
    const uint8_t tag = 0xa5;
    const uint8_t payload[] = {0xab, 0xcd};
    const opentlv_fixed_format_t format = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_element_t element = {{&tag, 1}, {NULL, 0}};
    size_t header, total, count, native;
    opentlv_size_t sum, decoded;
    uint8_t wire_length;

    if (opentlv_value_init(payload, sizeof payload, &element.value) != OPENTLV_OK ||
        opentlv_value_validate(&element.value) != OPENTLV_OK ||
        opentlv_fixed_format_header_size(&format, &header) != OPENTLV_OK ||
        opentlv_fixed_format_element_size(&format, &element, &total) != OPENTLV_OK ||
        opentlv_size_add(header, element.value.size, &sum) != OPENTLV_OK ||
        opentlv_size_to_native(sum, &native) != OPENTLV_OK || native != total || total != 4)
        return EXIT_FAILURE;

    if (opentlv_fixed_length_write(&format.length, element.value.size, &wire_length, 1, &count) !=
            OPENTLV_OK ||
        count != 1 || wire_length != sizeof payload ||
        opentlv_fixed_length_read(&format.length, &wire_length, 1, &decoded, &count) !=
            OPENTLV_OK ||
        decoded != sizeof payload || count != 1)
        return EXIT_FAILURE;

    opentlv_format_t generic;
    opentlv_decoded_t frame;
    uint8_t encoding[4];
    if (opentlv_format_init_fixed(&generic, &format) != OPENTLV_OK ||
        opentlv_format_encode(&generic, &element, NULL, encoding, sizeof encoding, &count, NULL) !=
            OPENTLV_OK ||
        count != sizeof encoding ||
        opentlv_format_decode(&generic, encoding, count, &frame, NULL) != OPENTLV_OK ||
        frame.framing.extent != count || frame.element.tag.data != encoding ||
        memcmp(frame.element.value.data, payload, sizeof payload) != 0)
        return EXIT_FAILURE;

    /* Exercise unassigned enum values through the C ABI. */
    const opentlv_fixed_length_t invalid = {1, (opentlv_byte_order_t)99};
    if (opentlv_fixed_length_read(&invalid, &wire_length, 1, &decoded, &count) !=
            OPENTLV_ERR_INVALID_ARG ||
        opentlv_fixed_length_write(&invalid, 0, &wire_length, 1, &count) !=
            OPENTLV_ERR_INVALID_ARG ||
        opentlv_result_category((opentlv_result_t)99) != OPENTLV_RESULT_CATEGORY_UNKNOWN ||
        strcmp(opentlv_result_string((opentlv_result_t)99), "unknown result") != 0)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
