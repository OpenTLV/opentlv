// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_DETAIL_FRAMING_H
#define OPENTLV_CORE_DETAIL_FRAMING_H

#include "opentlv/core/format.h"

/* C++ inline definitions have one identity across translation units.
 * C99 consumers instantiate only the operations they call. */
#ifdef __cplusplus
#define OPENTLV_DETAIL_IO_INLINE inline
extern "C" {
#else
#define OPENTLV_DETAIL_IO_INLINE static inline
#endif

OPENTLV_DETAIL_IO_INLINE const void *opentlv_detail_format_context(const opentlv_format_t *format)
{
    if (format->stream) {
        return &format->limits;
    }
    return (format->capabilities & OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN) ? &format->fixed
                                                                               : format->context;
}

#define OPENTLV_DETAIL_EMIT_FAILED(code, lead, prefix, tail, trailer)                              \
    ((code) != OPENTLV_OK || (lead) != (prefix) || (tail) != (trailer))

/* A successful measure already validated the logical sum and the caller
 * bounded total by its destination. Emit directly into the two framing spans. */
OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t opentlv_detail_emit_checked(
    const opentlv_format_t *format, const void *context, const opentlv_tag_t *tag,
    const opentlv_kind_t *kind, const opentlv_measurement_t *sizes, uint8_t *output, size_t total)
{
    const size_t prefix = (size_t)sizes->prefix;
    const size_t trailer = (size_t)sizes->trailer;
    size_t lead = ~prefix, tail = ~trailer;
    const opentlv_result_t result =
        format->ops->emit(context, tag, kind, sizes, output, prefix, output + (total - trailer),
                          trailer, &lead, &tail);
    if (OPENTLV_DETAIL_EMIT_FAILED(result, lead, prefix, tail, trailer)) {
        return OPENTLV_ERR_CALLBACK;
    }
    return OPENTLV_OK;
}

/* The only format with an in-place reservation stores its settings by value. */
OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_size_t
opentlv_detail_fixed_reservation_limit(const opentlv_fixed_format_t *fixed)
{
    return OPENTLV_SIZE_MAX >> (8 * (8 - fixed->length.size));
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t opentlv_detail_fixed_finish_reservation(
    const opentlv_fixed_format_t *fixed, uint8_t *prefix, size_t value)
{
    size_t written;
    return opentlv_fixed_length_write(&fixed->length, value, prefix + fixed->identifier.size,
                                      fixed->length.size, &written);
}

/* Initialization grants unmeasured BEGIN only to the built-in reservation codec. */
OPENTLV_DETAIL_IO_INLINE opentlv_size_t
opentlv_detail_reservation_limit(const opentlv_format_t *format)
{
    return opentlv_detail_fixed_reservation_limit(&format->fixed);
}

OPENTLV_DETAIL_IO_INLINE opentlv_result_t
opentlv_detail_finish_reservation(const opentlv_format_t *format, uint8_t *prefix, size_t value)
{
    return opentlv_detail_fixed_finish_reservation(&format->fixed, prefix, value);
}

#ifdef __cplusplus
}
#endif
#endif /* OPENTLV_CORE_DETAIL_FRAMING_H */
