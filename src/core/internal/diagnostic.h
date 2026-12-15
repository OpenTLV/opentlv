// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_INTERNAL_DIAGNOSTIC_H
#define OPENTLV_CORE_INTERNAL_DIAGNOSTIC_H

#include "opentlv/core/diagnostic.h"

static inline void opentlv_diagnostic_set_field(opentlv_diagnostic_t *diagnostic,
                                                opentlv_result_t result,
                                                opentlv_diagnostic_field_t field, size_t offset,
                                                uintmax_t required, uintmax_t available)
{
    *diagnostic = (opentlv_diagnostic_t){result, field, offset, required, available};
}

static inline opentlv_result_t opentlv_diagnostic_report(opentlv_diagnostic_t *diagnostic,
                                                         opentlv_result_t result)
{
    if (diagnostic) {
        opentlv_diagnostic_set_field(diagnostic, result, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0);
    }
    return result;
}

#endif /* OPENTLV_CORE_INTERNAL_DIAGNOSTIC_H */
