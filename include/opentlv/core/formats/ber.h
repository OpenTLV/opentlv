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
