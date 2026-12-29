// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_TLV_HPP
#define OPENTLV_TLV_HPP

/**
 * @file
 * @brief C++17 umbrella header for OpenTLV Core and IO.
 *
 * Exposes Fixed TLV, BER-TLV and custom format descriptors, typed views, flat and tree
 * readers and writers, and the corresponding public C declarations.
 */

#if !defined(__cplusplus) ||                                                                       \
    (__cplusplus < 201703L && (!defined(_MSVC_LANG) || _MSVC_LANG < 201703L))
#error "opentlv/tlv.hpp requires C++17"
#endif

#include "opentlv/tlv.h"
#include "opentlv/core/bytes.hpp"
#include "opentlv/core/format.hpp"
#include "opentlv/core/formats/ber.hpp"
#include "opentlv/core/formats/fixed.hpp"
#include "opentlv/core/structure.hpp"
#include "opentlv/io/format_io.hpp"
#include "opentlv/io/reader/reader.hpp"
#include "opentlv/io/reader/tree_reader.hpp"
#include "opentlv/io/writer/tree_writer.hpp"
#include "opentlv/io/writer/writer.hpp"

#endif /* OPENTLV_TLV_HPP */
