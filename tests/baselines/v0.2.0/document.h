/* v0.2.0 Document C ABI. Define OPENTLV_ABI_FUNCTION before including this list. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_builder_add,
                     (opentlv_document_builder_t *, const opentlv_event_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_builder_create,
                     (const opentlv_document_options_t *, opentlv_document_builder_t **))
OPENTLV_ABI_FUNCTION(void, opentlv_document_builder_destroy, (opentlv_document_builder_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_builder_finish,
                     (opentlv_document_builder_t *, opentlv_document_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_create,
                     (const opentlv_document_options_t *, opentlv_document_t **))
OPENTLV_ABI_FUNCTION(void, opentlv_document_destroy, (opentlv_document_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_element,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      opentlv_element_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_encode,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_fixed_format_t *, uint8_t *, size_t, opentlv_frame_t *, size_t,
                      size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_erase,
                     (opentlv_document_t *, const opentlv_document_node_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_find_child,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t *, const opentlv_tag_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_first_child,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_insert,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t *, const opentlv_element_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_insert_constructed,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t *, const opentlv_element_t *, opentlv_frame_t *,
                      size_t, const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_insert_subtree,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t *, const uint8_t *, size_t, opentlv_frame_t *,
                      size_t, const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_kind,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      opentlv_kind_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_last_child,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_measure,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_fixed_format_t *, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_next_sibling,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_parent,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_parse,
                     (const opentlv_document_options_t *, const uint8_t *, size_t,
                      opentlv_frame_t *, size_t, opentlv_document_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_prev_sibling,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_replace,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_element_t *, const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_replace_constructed,
                     (opentlv_document_t *, const opentlv_document_node_t *,
                      const opentlv_element_t *, opentlv_frame_t *, size_t,
                      const opentlv_document_node_t **))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_revision,
                     (const opentlv_document_t *, uint64_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_document_source_location,
                     (const opentlv_document_t *, const opentlv_document_node_t *,
                      opentlv_document_source_location_t *))
