/* BER descriptor and standalone field functions. */
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_format_init_ber, (opentlv_format_t *, const opentlv_ber_limits_t *))
OPENTLV_ABI_FUNCTION(opentlv_ber_limits_t, opentlv_ber_default_limits, (void))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_identifier_read,
                     (const opentlv_ber_limits_t *, const uint8_t *, size_t,
                      opentlv_ber_identifier_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_identifier_number,
                     (const opentlv_ber_limits_t *, opentlv_tag_t, uint64_t *,
                      opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_identifier_measure,
                     (const opentlv_ber_limits_t *, opentlv_ber_class_t, opentlv_kind_t,
                      uint64_t, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_identifier_encode,
                     (const opentlv_ber_limits_t *, opentlv_ber_class_t, opentlv_kind_t,
                      uint64_t, uint8_t *, size_t, size_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_length_read,
                     (const uint8_t *, size_t, uint64_t *, size_t *, opentlv_format_diagnostic_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_length_measure, (uint64_t, size_t *))
OPENTLV_ABI_FUNCTION(opentlv_result_t, opentlv_ber_length_encode,
                     (uint64_t, uint8_t *, size_t, size_t *, opentlv_format_diagnostic_t *))
