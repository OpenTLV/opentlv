/* v0.2.0 IO C ABI. Define OPENTLV_ABI_FUNCTION before including this list. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_element_read,
                     (const uint8_t *, size_t, const opentlv_fixed_format_t *, opentlv_element_t *,
                      size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_element_read_with_diagnostic,
                     (const uint8_t *, size_t, const opentlv_fixed_format_t *, opentlv_element_t *,
                      size_t *, opentlv_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_reader_init,
                     (opentlv_reader_t *, const uint8_t *, size_t, const opentlv_fixed_format_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_reader_next,
                     (opentlv_reader_t *, opentlv_element_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_reader_next_with_diagnostic,
                     (opentlv_reader_t *, opentlv_element_t *, opentlv_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_reader_init,
                     (opentlv_tree_reader_t *, const uint8_t *, size_t,
                      const opentlv_fixed_format_t *, const opentlv_classifier_t *,
                      opentlv_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_reader_next,
                     (opentlv_tree_reader_t *, opentlv_event_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_reader_next_with_diagnostic,
                     (opentlv_tree_reader_t *, opentlv_event_t *, opentlv_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_reader_skip, (opentlv_tree_reader_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_writer_init,
                     (opentlv_tree_writer_t *, uint8_t *, size_t, const opentlv_fixed_format_t *,
                      const opentlv_classifier_t *, opentlv_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_writer_write,
                     (opentlv_tree_writer_t *, const opentlv_event_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_writer_write_with_diagnostic,
                     (opentlv_tree_writer_t *, const opentlv_event_t *, opentlv_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_tree_writer_finish, (const opentlv_tree_writer_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_element_write,
                     (uint8_t *, size_t, const opentlv_fixed_format_t *, const opentlv_element_t *,
                      size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_element_write_with_diagnostic,
                     (uint8_t *, size_t, const opentlv_fixed_format_t *, const opentlv_element_t *,
                      size_t *, opentlv_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_writer_init,
                     (opentlv_writer_t *, uint8_t *, size_t, const opentlv_fixed_format_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_writer_write,
                     (opentlv_writer_t *, const opentlv_element_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_writer_write_with_diagnostic,
                     (opentlv_writer_t *, const opentlv_element_t *, opentlv_diagnostic_t *))
