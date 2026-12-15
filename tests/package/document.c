#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>

#include <stdlib.h>

static opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)context;
    (void)tag;
    *kind = OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int main(void)
{
    const opentlv_document_options_t options = {
        {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, {classify, NULL}, NULL, 0, 1, 2, 0};
    opentlv_document_t *document = NULL;
    if (opentlv_document_create(&options, &document) != OPENTLV_OK)
        return EXIT_FAILURE;

    const uint8_t tag = 1;
    const opentlv_element_t element = {{&tag, 1}, {NULL, 0}};
    const opentlv_document_node_t *inserted = NULL, *first = NULL;
    const int success =
        opentlv_document_insert(document, NULL, NULL, &element, &inserted) == OPENTLV_OK &&
        opentlv_document_first_child(document, NULL, &first) == OPENTLV_OK && first != NULL &&
        first == inserted;
    opentlv_document_destroy(document);
    if (!success)
        return EXIT_FAILURE;
    opentlv_document_format_options_t generic = {{0}, {classify, NULL}, NULL, 0, 1, 2, 0};
    const uint8_t input[] = {1, 0};
    if (opentlv_format_init_fixed(&generic.format, &options.format) != OPENTLV_OK ||
        opentlv_document_parse_format(&generic, input, sizeof input, NULL, 0, &document) !=
            OPENTLV_OK)
        return EXIT_FAILURE;
    size_t size = 0;
    uint8_t bytes[2] = {0, 0};
    const int encoded = opentlv_document_encode_format(document, NULL, NULL, NULL, bytes,
                                                       sizeof bytes, &size) == OPENTLV_OK &&
                        size == sizeof input && bytes[0] == 1 && bytes[1] == 0;
    opentlv_document_destroy(document);
    return encoded ? EXIT_SUCCESS : EXIT_FAILURE;
}
