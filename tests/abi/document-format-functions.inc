/* Generic Document additions to the released C signature inventory. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_create_format,
                     (const opentlv_document_format_options_t *, opentlv_document_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_parse_format,
                     (const opentlv_document_format_options_t *, const uint8_t *, size_t,
                      opentlv_read_frame_t *, size_t, opentlv_document_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_insert_subtree_format,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t *, const uint8_t *, size_t,
                      opentlv_read_frame_t *, size_t, const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_insert_constructed_format,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t *, const opentlv_element_t *,
                      opentlv_read_frame_t *, size_t, const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_replace_constructed_format,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_element_t *, opentlv_read_frame_t *, size_t,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_builder_create_format,
                     (const opentlv_document_format_options_t *, opentlv_document_builder_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_builder_add_source,
                     (opentlv_document_builder_t *, const opentlv_event_t *,
                      const opentlv_document_source_location_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_requirements,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_format_t *, opentlv_document_requirements_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_measure_format,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_format_t *, const opentlv_document_workspace_t *, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_encode_format,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_format_t *, const opentlv_document_workspace_t *, uint8_t *,
                      size_t, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_source_span,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      opentlv_document_source_span_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_node_form,
                     (const opentlv_document_t *, const opentlv_document_node_t *, opentlv_form_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_set_form,
                     (opentlv_document_t *, const opentlv_document_node_t *, opentlv_form_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_builder_add_form,
                     (opentlv_document_builder_t *, const opentlv_event_t *, const opentlv_form_t *,
                      const opentlv_document_source_location_t *))
