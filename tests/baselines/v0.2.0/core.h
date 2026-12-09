/* v0.2.0 Core C ABI. Define OPENTLV_ABI_FUNCTION before including this list. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_classifier_classify,
                     (const opentlv_classifier_t *, const opentlv_tag_t *, opentlv_kind_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_fixed_format_element_size,
                     (const opentlv_fixed_format_t *, const opentlv_element_t *, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_fixed_format_header_size,
                     (const opentlv_fixed_format_t *, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_fixed_length_read,
                     (const opentlv_fixed_length_t *, const uint8_t *, size_t, opentlv_size_t *,
                      size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_fixed_length_write,
                     (const opentlv_fixed_length_t *, opentlv_size_t, uint8_t *, size_t, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_category_t, opentlv_result_category, (opentlv_result_t))
OPENTLV_ABI_FUNCTION(const char *, opentlv_result_string, (opentlv_result_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_size_add,
                     (opentlv_size_t, opentlv_size_t, opentlv_size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_size_to_native, (opentlv_size_t, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_value_init,
                     (const uint8_t *, opentlv_size_t, opentlv_value_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_value_validate, (const opentlv_value_t *))
