// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_DIAGNOSTIC_HPP
#define OPENTLV_CORE_DIAGNOSTIC_HPP

#include "opentlv/core/attributes.h"
#include "opentlv/core/diagnostic.h"
#include "opentlv/core/result.hpp"
#include <cstddef>
#include <cstdint>

namespace opentlv {

enum class diagnostic_field {
    none = OPENTLV_DIAGNOSTIC_FIELD_NONE,
    tag = OPENTLV_DIAGNOSTIC_FIELD_TAG,
    length = OPENTLV_DIAGNOSTIC_FIELD_LENGTH,
    value = OPENTLV_DIAGNOSTIC_FIELD_VALUE,
    element = OPENTLV_DIAGNOSTIC_FIELD_ELEMENT,
    framing = OPENTLV_DIAGNOSTIC_FIELD_FRAMING,
    trailer = OPENTLV_DIAGNOSTIC_FIELD_TRAILER
};

OPENTLV_NODISCARD constexpr opentlv_diagnostic_field_t to_c(diagnostic_field part) noexcept
{
    return static_cast<opentlv_diagnostic_field_t>(part);
}

OPENTLV_NODISCARD constexpr diagnostic_field from_c(opentlv_diagnostic_field_t part) noexcept
{
    return static_cast<diagnostic_field>(part);
}

/** Owned details of a bounded IO operation. Counts are in bytes. */
struct diagnostic {
    opentlv::result result = opentlv::result::ok;
    diagnostic_field field = diagnostic_field::none;
    std::size_t offset = 0;
    std::uintmax_t required = 0;
    std::uintmax_t available = 0;
};

OPENTLV_NODISCARD constexpr opentlv_diagnostic_t to_c(const diagnostic &details) noexcept
{
    return {to_c(details.result), to_c(details.field), details.offset, details.required,
            details.available};
}

OPENTLV_NODISCARD constexpr diagnostic from_c(const opentlv_diagnostic_t &details) noexcept
{
    return {from_c(details.result), from_c(details.field), details.offset, details.required,
            details.available};
}

} // namespace opentlv

#endif /* OPENTLV_CORE_DIAGNOSTIC_HPP */
