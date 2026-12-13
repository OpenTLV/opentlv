#include <opentlv/document/document.h>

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
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
