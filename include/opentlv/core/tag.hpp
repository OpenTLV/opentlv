// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_TAG_HPP
#define OPENTLV_CORE_TAG_HPP

#include "opentlv/core/attributes.h"
#include "opentlv/core/tag.h"
#include <cstddef>
#include <cstdint>

namespace opentlv {

/** Tag bytes in wire order. Copies borrow the same unchanged storage. */
struct tag_view {
    const std::uint8_t *data = nullptr;
    std::size_t size = 0;
};

OPENTLV_NODISCARD constexpr opentlv_tag_t to_c(tag_view tag) noexcept
{
    return {tag.data, tag.size};
}

OPENTLV_NODISCARD constexpr tag_view from_c(opentlv_tag_t tag) noexcept
{
    return {tag.data, tag.size};
}

} // namespace opentlv

#endif /* OPENTLV_CORE_TAG_HPP */
