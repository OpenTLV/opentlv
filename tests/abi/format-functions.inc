/* Generic Core additions to the released C signature inventory. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_init,
                     (opentlv_format_t *, unsigned, const opentlv_format_ops_t *, const void *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_init_fixed,
                     (opentlv_format_t *, const opentlv_fixed_format_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_classify,
                     (const opentlv_format_t *, const opentlv_tag_t *, opentlv_kind_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_decode,
                     (const opentlv_format_t *, const uint8_t *, size_t, opentlv_decoded_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_measure,
                     (const opentlv_format_t *, const opentlv_tag_t *, opentlv_size_t,
                      const opentlv_kind_t *, opentlv_measurement_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_encode,
                     (const opentlv_format_t *, const opentlv_element_t *, const opentlv_kind_t *,
                      uint8_t *, size_t, size_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_decode_with_workspace,
                     (const opentlv_format_t *, const uint8_t *, size_t, opentlv_read_frame_t *,
                      size_t, opentlv_decoded_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_scan_event,
                     (const opentlv_format_t *, const uint8_t *, size_t, opentlv_scan_t *,
                      const opentlv_classifier_t *, int, opentlv_event_t *, opentlv_decoded_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_measure_form,
                     (const opentlv_format_t *, const opentlv_tag_t *, opentlv_size_t,
                      const opentlv_kind_t *, const opentlv_form_t *, opentlv_measurement_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_measure_checked,
                     (const opentlv_format_t *, const opentlv_element_t *, const opentlv_kind_t *,
                      const opentlv_form_t *, opentlv_read_frame_t *, size_t, opentlv_size_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_encode_form,
                     (const opentlv_format_t *, const opentlv_element_t *, const opentlv_kind_t *,
                      const opentlv_form_t *, opentlv_read_frame_t *, size_t, uint8_t *, size_t,
                      size_t *, opentlv_format_diagnostic_t *))
