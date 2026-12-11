// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_ATTRIBUTES_H
#define OPENTLV_CORE_ATTRIBUTES_H

#include "opentlv/core/compiler.h"

/**
 * @file
 * @ingroup core
 * @brief Portable attributes and compile-time assertions built on opentlv/core/compiler.h.
 *
 * OpenTLV supplies OPENTLV_NODISCARD, OPENTLV_MAYBE_UNUSED and OPENTLV_FALLTHROUGH.
 * Each expands to a standard attribute in C23 and C++17 or later, a compiler
 * attribute in earlier modes when supported, or an empty replacement otherwise.
 * These names and OPENTLV_STATIC_ASSERT are reserved on first inclusion.
 */

/** @addtogroup core
 * @{
 */

#if defined(OPENTLV_NODISCARD) || defined(OPENTLV_MAYBE_UNUSED) || defined(OPENTLV_FALLTHROUGH)
#error "OpenTLV reserves OPENTLV_NODISCARD, OPENTLV_MAYBE_UNUSED and OPENTLV_FALLTHROUGH"
#endif

#ifdef OPENTLV_STATIC_ASSERT
#error "OpenTLV reserves OPENTLV_STATIC_ASSERT"
#endif

/* MSVC reports the selected C++ standard in _MSVC_LANG even when
 * __cplusplus retains its default value. */
#if OPENTLV_HAS_C23 || (defined(__cplusplus) && __cplusplus >= 201703L) ||                         \
    (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#define OPENTLV_DETAIL_HAS_STD_ATTR 1
#else
#define OPENTLV_DETAIL_HAS_STD_ATTR 0
#endif

/**
 * @brief Marks a function whose return value must not be silently discarded.
 *
 * Expands to the standard `[[nodiscard]]` attribute in C++17 or newer or in
 * C23, to `__attribute__((warn_unused_result))` on compilers that recognize
 * it (GCC, Clang), and to nothing otherwise.
 */
#if OPENTLV_DETAIL_HAS_STD_ATTR
#define OPENTLV_NODISCARD [[nodiscard]]
#elif OPENTLV_HAS_ATTRIBUTE(warn_unused_result)
#define OPENTLV_NODISCARD __attribute__((warn_unused_result))
#else
#define OPENTLV_NODISCARD
#endif

/**
 * @brief Marks a declaration that may be intentionally unused.
 *
 * Expands to the standard `[[maybe_unused]]` attribute in C++17 or newer or
 * in C23, to `__attribute__((unused))` on compilers that recognize it (GCC,
 * Clang), and to nothing otherwise, including the C99 baseline.
 */
#if OPENTLV_DETAIL_HAS_STD_ATTR
#define OPENTLV_MAYBE_UNUSED [[maybe_unused]]
#elif OPENTLV_HAS_ATTRIBUTE(unused)
#define OPENTLV_MAYBE_UNUSED __attribute__((unused))
#else
#define OPENTLV_MAYBE_UNUSED
#endif

/**
 * @brief Marks an intentional fall-through between adjacent `switch` cases.
 *
 * Used as a standalone statement, `OPENTLV_FALLTHROUGH;`, as the last statement
 * of a `case` that intentionally falls into the next one. Expands to the
 * standard `[[fallthrough]]` attribute in C++17 or newer or in C23, to
 * `__attribute__((fallthrough))` on compilers that recognize it (GCC,
 * Clang), and to nothing otherwise, including the C99 baseline, where the
 * caller-supplied `;` alone forms a valid empty statement.
 */
#if OPENTLV_DETAIL_HAS_STD_ATTR
#define OPENTLV_FALLTHROUGH [[fallthrough]]
#elif OPENTLV_HAS_ATTRIBUTE(fallthrough)
#define OPENTLV_FALLTHROUGH __attribute__((fallthrough))
#else
#define OPENTLV_FALLTHROUGH
#endif

#undef OPENTLV_DETAIL_HAS_STD_ATTR

/**
 * @brief Requires a nonzero integer constant expression at file or block scope.
 *
 * Supply a string literal for the diagnostic and end the declaration with a
 * semicolon. In C99 the diagnostic may omit the message.
 */
#if defined(__cplusplus) || OPENTLV_HAS_C23
#define OPENTLV_STATIC_ASSERT(expr, msg) static_assert((expr), msg)
#elif OPENTLV_HAS_C11
#define OPENTLV_STATIC_ASSERT(expr, msg) _Static_assert((expr), msg)
#else
/* A function with linkage cannot have a variably modified return type.
 * A false constant gives a negative bound. Every true constant declares the
 * same function returning a pointer to char[1], with no definition needed. */
#define OPENTLV_STATIC_ASSERT(expr, msg)                                                           \
    extern char (*opentlv_detail_static_assert(void))[(expr) ? 1 : -1]
#endif

/** @} */

#endif /* OPENTLV_CORE_ATTRIBUTES_H */
