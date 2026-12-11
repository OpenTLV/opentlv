// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_ELEMENT_HPP
#define OPENTLV_CORE_ELEMENT_HPP

#include "opentlv/core/attributes.h"
#include "opentlv/core/element.h"
#include "opentlv/core/tag.hpp"
#include "opentlv/core/value.hpp"

namespace opentlv {

/** A tag and payload borrowing their backing bytes through the last use of any copy. */
struct element_view {
    tag_view tag{};
    value_view value{};
};

OPENTLV_NODISCARD constexpr opentlv_element_t to_c(const element_view &element) noexcept
{
    return {to_c(element.tag), to_c(element.value)};
}

OPENTLV_NODISCARD constexpr element_view from_c(const opentlv_element_t &element) noexcept
{
    return {from_c(element.tag), from_c(element.value)};
}

} // namespace opentlv

#endif /* OPENTLV_CORE_ELEMENT_HPP */
