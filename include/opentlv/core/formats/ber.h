// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_FORMATS_BER_H
#define OPENTLV_CORE_FORMATS_BER_H

#include "opentlv/core/format.h"

#ifndef OPENTLV_BER_API
#define OPENTLV_BER_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** Inclusive limits. Standalone identifier operations use max_tag_octets. */
typedef struct opentlv_ber_limits {
    size_t max_tag_octets;
    opentlv_size_t max_value_octets;
    size_t max_depth;
} opentlv_ber_limits_t;

typedef enum opentlv_ber_class {
    OPENTLV_BER_CLASS_UNIVERSAL = 0,
    OPENTLV_BER_CLASS_APPLICATION = 1,
    OPENTLV_BER_CLASS_CONTEXT_SPECIFIC = 2,
    OPENTLV_BER_CLASS_PRIVATE = 3
} opentlv_ber_class_t;

typedef struct opentlv_ber_identifier {
    opentlv_tag_t raw;
    opentlv_ber_class_t tag_class;
    opentlv_kind_t kind;
} opentlv_ber_identifier_t;

OPENTLV_NODISCARD OPENTLV_BER_API opentlv_ber_limits_t opentlv_ber_default_limits(void);

/** Read one identifier prefix, even when its number exceeds UINT64_MAX.
 * The raw view borrows the input. Keep the referenced bytes alive and unchanged.
 */
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_ber_identifier_read(const opentlv_ber_limits_t *limits, const uint8_t *input, size_t size,
                            opentlv_ber_identifier_t *out, opentlv_format_diagnostic_t *diag);

/** Convert exactly one complete identifier. OVERFLOW preserves number. */
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_ber_identifier_number(const opentlv_ber_limits_t *limits, opentlv_tag_t raw,
                              uint64_t *number, opentlv_format_diagnostic_t *diag);
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_ber_identifier_measure(const opentlv_ber_limits_t *limits, opentlv_ber_class_t tag_class,
                               opentlv_kind_t kind, uint64_t number, size_t *size);
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_ber_identifier_encode(const opentlv_ber_limits_t *limits, opentlv_ber_class_t tag_class,
                              opentlv_kind_t kind, uint64_t number, uint8_t *output,
                              size_t capacity, size_t *written, opentlv_format_diagnostic_t *diag);

/** Read one definite length prefix. The logical count requires no payload storage. */
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_ber_length_read(const uint8_t *input, size_t size, uint64_t *count, size_t *consumed,
                        opentlv_format_diagnostic_t *diag);
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t opentlv_ber_length_measure(uint64_t count,
                                                                              size_t *size);
/** Both encoders emit shortest form. A short buffer publishes the required width
 * in written. Other failures preserve written. Destination bytes change only on success.
 * Supply disjoint buffers and output parameters.
 */
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_ber_length_encode(uint64_t count, uint8_t *output, size_t capacity, size_t *written,
                          opentlv_format_diagnostic_t *diag);

/** Initialize the bounded definite-length BER profile (OpenTLV::ber).
 * No caller-owned configuration. Identifiers encode numbers up to 16383,
 * values occupy up to 65535 octets, and structural BEGIN requires a size.
 */
OPENTLV_NODISCARD OPENTLV_BER_API opentlv_result_t
opentlv_format_init_ber(opentlv_format_t *format);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_FORMATS_BER_H */
