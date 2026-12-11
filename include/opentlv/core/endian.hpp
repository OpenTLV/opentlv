// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_ENDIAN_HPP
#define OPENTLV_CORE_ENDIAN_HPP

#include "opentlv/core/attributes.h"
#include "opentlv/core/endian.h"

namespace opentlv {

enum class byte_order {
    unknown = OPENTLV_BYTE_ORDER_UNKNOWN,
    big_endian = OPENTLV_BYTE_ORDER_BIG_ENDIAN,
    little_endian = OPENTLV_BYTE_ORDER_LITTLE_ENDIAN
};

/** Pass unsupported orders to the C format validator as unknown. */
OPENTLV_NODISCARD constexpr opentlv_byte_order_t to_c(byte_order order) noexcept
{
    switch (order) {
    case byte_order::big_endian:
        return OPENTLV_BYTE_ORDER_BIG_ENDIAN;
    case byte_order::little_endian:
        return OPENTLV_BYTE_ORDER_LITTLE_ENDIAN;
    default:
        return OPENTLV_BYTE_ORDER_UNKNOWN;
    }
}

OPENTLV_NODISCARD constexpr byte_order from_c(opentlv_byte_order_t order) noexcept
{
    return static_cast<byte_order>(order);
}

} // namespace opentlv

#endif /* OPENTLV_CORE_ENDIAN_HPP */
