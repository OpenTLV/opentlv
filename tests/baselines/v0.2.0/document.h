/* v0.2.0 Document C ABI. Define OPENTLV_ABI_FUNCTION before including this list. */
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_builder_add,
                     (tlv_document_builder_t *, const tlv_event_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_builder_create,
                     (const tlv_document_options_t *, tlv_document_builder_t **))
OPENTLV_ABI_FUNCTION(void, tlv_document_builder_destroy, (tlv_document_builder_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_builder_finish,
                     (tlv_document_builder_t *, tlv_document_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_create,
                     (const tlv_document_options_t *, tlv_document_t **))
OPENTLV_ABI_FUNCTION(void, tlv_document_destroy, (tlv_document_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_element,
                     (const tlv_document_t *, const tlv_node_t *, tlv_element_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_encode,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_fixed_format_t *,
                      uint8_t *, size_t, tlv_frame_t *, size_t, size_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_erase, (tlv_document_t *, const tlv_node_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_find_child,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_node_t *,
                      const tlv_tag_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_first_child,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_insert,
                     (tlv_document_t *, const tlv_node_t *, const tlv_node_t *,
                      const tlv_element_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_insert_constructed,
                     (tlv_document_t *, const tlv_node_t *, const tlv_node_t *,
                      const tlv_element_t *, tlv_frame_t *, size_t, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_insert_subtree,
                     (tlv_document_t *, const tlv_node_t *, const tlv_node_t *, const uint8_t *,
                      size_t, tlv_frame_t *, size_t, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_kind,
                     (const tlv_document_t *, const tlv_node_t *, tlv_kind_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_last_child,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_measure,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_fixed_format_t *,
                      size_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_next_sibling,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_parent,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_parse,
                     (const tlv_document_options_t *, const uint8_t *, size_t, tlv_frame_t *,
                      size_t, tlv_document_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_prev_sibling,
                     (const tlv_document_t *, const tlv_node_t *, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_replace,
                     (tlv_document_t *, const tlv_node_t *, const tlv_element_t *,
                      const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_replace_constructed,
                     (tlv_document_t *, const tlv_node_t *, const tlv_element_t *, tlv_frame_t *,
                      size_t, const tlv_node_t **))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_revision, (const tlv_document_t *, uint64_t *))
OPENTLV_ABI_FUNCTION(tlv_result_t, tlv_document_source_location,
                     (const tlv_document_t *, const tlv_node_t *, tlv_source_location_t *))
