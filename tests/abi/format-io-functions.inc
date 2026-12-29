/* Generic IO additions to the released C signature inventory. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_reader_init,
                     (opentlv_format_reader_t *, const uint8_t *, size_t, const opentlv_format_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_reader_next,
                     (opentlv_format_reader_t *, opentlv_decoded_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_writer_init,
                     (opentlv_format_writer_t *, uint8_t *, size_t, const opentlv_format_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_writer_write,
                     (opentlv_format_writer_t *, const opentlv_element_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_reader_init,
                     (opentlv_format_tree_reader_t *, const uint8_t *, size_t,
                      const opentlv_format_t *, const opentlv_classifier_t *,
                      opentlv_read_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_reader_next,
                     (opentlv_format_tree_reader_t *, opentlv_event_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_reader_skip,
                     (opentlv_format_tree_reader_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_writer_init,
                     (opentlv_format_tree_writer_t *, uint8_t *, size_t, const opentlv_format_t *,
                      const opentlv_classifier_t *, opentlv_write_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_writer_write,
                     (opentlv_format_tree_writer_t *, const opentlv_event_t *,
                      const opentlv_size_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_writer_finish,
                     (const opentlv_format_tree_writer_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_reader_init_workspace,
                     (opentlv_format_reader_t *, const uint8_t *, size_t, const opentlv_format_t *,
                      opentlv_read_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_reader_init_workspace,
                     (opentlv_format_tree_reader_t *, const uint8_t *, size_t, const opentlv_format_t *,
                      const opentlv_classifier_t *, opentlv_read_frame_t *, size_t, opentlv_read_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_reader_extend, (opentlv_format_reader_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_reader_extend, (opentlv_format_tree_reader_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_reader_skip_diagnostic,
                     (opentlv_format_tree_reader_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_writer_init_workspace,
                     (opentlv_format_writer_t *, uint8_t *, size_t, const opentlv_format_t *,
                      opentlv_read_frame_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_writer_write_form,
                     (opentlv_format_writer_t *, const opentlv_element_t *, const opentlv_form_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_writer_write_form,
                     (opentlv_format_tree_writer_t *, const opentlv_event_t *, const opentlv_form_t *,
                      const opentlv_size_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_writer_extend, (opentlv_format_writer_t *, size_t))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_tree_writer_extend, (opentlv_format_tree_writer_t *, size_t))
