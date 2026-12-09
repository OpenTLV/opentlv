// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_ENDIAN_H
#define OPENTLV_CORE_ENDIAN_H

/** @file
 * @brief Wire byte order for integer fields.
 * @ingroup core
 */

/** @brief Byte order of an unsigned wire integer. A format must select an order. */
typedef enum opentlv_byte_order {
    OPENTLV_BYTE_ORDER_UNKNOWN = 0,
    OPENTLV_BYTE_ORDER_BIG_ENDIAN,
    OPENTLV_BYTE_ORDER_LITTLE_ENDIAN
} opentlv_byte_order_t;

#endif /* OPENTLV_CORE_ENDIAN_H */
