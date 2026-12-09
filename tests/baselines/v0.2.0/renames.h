#ifndef OPENTLV_TESTS_V0_2_0_RENAMES_H
#define OPENTLV_TESTS_V0_2_0_RENAMES_H

/* Reviewed v0.2.0 names for every v0.1.0 C identifier and C++ declaration.
 * The library provides no compatibility aliases. Tests include this map
 * before the unchanged v0.1.0 probes so each released function, record,
 * enumerator and macro is still checked under its current name.
 * Each line maps one v0.1.0 name to its v0.2.0 name. */

#define tlv_byte_order opentlv_byte_order
#define tlv_byte_order_t opentlv_byte_order_t
#define tlv_diagnostic opentlv_diagnostic
#define tlv_diagnostic_t opentlv_diagnostic_t
#define tlv_element_t opentlv_element_t
#define tlv_field opentlv_diagnostic_field
#define tlv_field_t opentlv_diagnostic_field_t
#define tlv_fixed_element_size opentlv_fixed_format_element_size
#define tlv_fixed_format opentlv_fixed_format
#define tlv_fixed_format_t opentlv_fixed_format_t
#define tlv_fixed_header_size opentlv_fixed_format_header_size
#define tlv_fixed_identifier opentlv_fixed_identifier
#define tlv_fixed_identifier_t opentlv_fixed_identifier_t
#define tlv_fixed_length opentlv_fixed_length
#define tlv_fixed_length_read opentlv_fixed_length_read
#define tlv_fixed_length_t opentlv_fixed_length_t
#define tlv_fixed_length_write opentlv_fixed_length_write
#define tlv_length_t opentlv_length_t
#define tlv_read opentlv_element_read
#define tlv_read_with_diagnostic opentlv_element_read_with_diagnostic
#define tlv_reader opentlv_reader
#define tlv_reader_init opentlv_reader_init
#define tlv_reader_next opentlv_reader_next
#define tlv_reader_next_with_diagnostic opentlv_reader_next_with_diagnostic
#define tlv_reader_t opentlv_reader_t
#define tlv_result opentlv_result
#define tlv_result_category opentlv_result_category
#define tlv_result_category_t opentlv_result_category_t
#define tlv_result_string opentlv_result_string
#define tlv_result_t opentlv_result_t
#define tlv_size_add opentlv_size_add
#define tlv_size_t opentlv_size_t
#define tlv_size_to_native opentlv_size_to_native
#define tlv_tag_t opentlv_tag_t
#define tlv_value_init opentlv_value_init
#define tlv_value_t opentlv_value_t
#define tlv_value_validate opentlv_value_validate
#define tlv_write opentlv_element_write
#define tlv_write_with_diagnostic opentlv_element_write_with_diagnostic
#define tlv_writer opentlv_writer
#define tlv_writer_init opentlv_writer_init
#define tlv_writer_t opentlv_writer_t
#define tlv_writer_write opentlv_writer_write
#define tlv_writer_write_with_diagnostic opentlv_writer_write_with_diagnostic
#define TLV_BYTE_ORDER_BIG_ENDIAN OPENTLV_BYTE_ORDER_BIG_ENDIAN
#define TLV_BYTE_ORDER_LITTLE_ENDIAN OPENTLV_BYTE_ORDER_LITTLE_ENDIAN
#define TLV_BYTE_ORDER_UNKNOWN OPENTLV_BYTE_ORDER_UNKNOWN
#define TLV_C11 OPENTLV_C11
#define TLV_C17 OPENTLV_C17
#define TLV_C23 OPENTLV_C23
#define TLV_C99 OPENTLV_C99
#define TLV_CATEGORY_CAPACITY OPENTLV_RESULT_CATEGORY_CAPACITY
#define TLV_CATEGORY_END OPENTLV_RESULT_CATEGORY_END
#define TLV_CATEGORY_INVALID_ARGUMENT OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT
#define TLV_CATEGORY_MALFORMED_DATA OPENTLV_RESULT_CATEGORY_MALFORMED_DATA
#define TLV_CATEGORY_RANGE OPENTLV_RESULT_CATEGORY_RANGE
#define TLV_CATEGORY_SUCCESS OPENTLV_RESULT_CATEGORY_SUCCESS
#define TLV_CATEGORY_TRUNCATED OPENTLV_RESULT_CATEGORY_TRUNCATED
#define TLV_CATEGORY_UNKNOWN OPENTLV_RESULT_CATEGORY_UNKNOWN
#define TLV_C_VERSION OPENTLV_C_VERSION
#define TLV_END OPENTLV_END
#define TLV_ERR_BUFFER_TOO_SHORT OPENTLV_ERR_BUFFER_TOO_SHORT
#define TLV_ERR_INVALID_ARG OPENTLV_ERR_INVALID_ARG
#define TLV_ERR_INVALID_LENGTH OPENTLV_ERR_INVALID_LENGTH
#define TLV_ERR_INVALID_TAG_SIZE OPENTLV_ERR_INVALID_TAG_SIZE
#define TLV_ERR_NATIVE_SIZE OPENTLV_ERR_NATIVE_SIZE
#define TLV_ERR_NULL_ARG OPENTLV_ERR_NULL_ARG
#define TLV_ERR_OVERFLOW OPENTLV_ERR_OVERFLOW
#define TLV_ERR_TRUNCATED OPENTLV_ERR_TRUNCATED
#define TLV_FALLTHROUGH OPENTLV_FALLTHROUGH
#define TLV_FIELD_ELEMENT OPENTLV_DIAGNOSTIC_FIELD_ELEMENT
#define TLV_FIELD_LENGTH OPENTLV_DIAGNOSTIC_FIELD_LENGTH
#define TLV_FIELD_NONE OPENTLV_DIAGNOSTIC_FIELD_NONE
#define TLV_FIELD_TAG OPENTLV_DIAGNOSTIC_FIELD_TAG
#define TLV_FIELD_VALUE OPENTLV_DIAGNOSTIC_FIELD_VALUE
#define TLV_HAS_ATTRIBUTE OPENTLV_HAS_ATTRIBUTE
#define TLV_HAS_BUILTIN OPENTLV_HAS_BUILTIN
#define TLV_HAS_C11 OPENTLV_HAS_C11
#define TLV_HAS_C17 OPENTLV_HAS_C17
#define TLV_HAS_C23 OPENTLV_HAS_C23
#define TLV_HAS_DECLSPEC_ATTRIBUTE OPENTLV_HAS_DECLSPEC_ATTRIBUTE
#define TLV_MAYBE_UNUSED OPENTLV_MAYBE_UNUSED
#define TLV_NODISCARD OPENTLV_NODISCARD
#define TLV_OK OPENTLV_OK
#define TLV_SIZE_MAX OPENTLV_SIZE_MAX

#ifdef __cplusplus
#include <opentlv/tlv.hpp>

/* v0.1.0 C++ namespaces and names. v0.2.0 declares everything in opentlv,
 * renames category to result_category and field to diagnostic_field, and
 * renames the function result_category to category. */
namespace opentlv::core {
using ::opentlv::byte_order;
using ::opentlv::byte_view;
using ::opentlv::diagnostic;
using ::opentlv::element_size;
using ::opentlv::element_view;
using ::opentlv::fixed_format;
using ::opentlv::fixed_identifier;
using ::opentlv::fixed_length;
using ::opentlv::from_c;
using ::opentlv::header_size;
using ::opentlv::length_view;
using ::opentlv::logical_size;
using ::opentlv::make_value_view;
using ::opentlv::mutable_byte_view;
using ::opentlv::read_length;
using ::opentlv::result;
using ::opentlv::result_string;
using ::opentlv::size_add;
using ::opentlv::size_to_native;
using ::opentlv::tag_view;
using ::opentlv::to_c;
using ::opentlv::validate;
using ::opentlv::value_view;
using ::opentlv::write_length;
using category = ::opentlv::result_category;
using field = ::opentlv::diagnostic_field;
inline constexpr auto &result_category = ::opentlv::category;
} // namespace opentlv::core

namespace opentlv::io {
using ::opentlv::read;
using ::opentlv::reader;
using ::opentlv::write;
using ::opentlv::writer;
} // namespace opentlv::io
#endif

#endif /* OPENTLV_TESTS_V0_2_0_RENAMES_H */
