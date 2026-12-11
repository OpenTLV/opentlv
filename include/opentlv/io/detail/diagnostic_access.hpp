// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_DETAIL_DIAGNOSTIC_ACCESS_HPP
#define OPENTLV_IO_DETAIL_DIAGNOSTIC_ACCESS_HPP

#include "opentlv/core/diagnostic.hpp"

namespace opentlv::detail {

class diagnostic_access {
public:
    // The C operation fills every diagnostic field on success, end and error.
    template<auto Operation, typename... Args>
    [[nodiscard]] static result call(diagnostic *details, Args... args) noexcept
    {
        if (!details) {
            return from_c(Operation(args..., nullptr));
        }
        opentlv_diagnostic_t native;
        const auto code = Operation(args..., &native);
        *details = from_c(native);
        return from_c(code);
    }

    [[nodiscard]] static result uninitialized(diagnostic *details) noexcept
    {
        if (details) {
            *details = {result::invalid_arg};
        }
        return result::invalid_arg;
    }
};

} // namespace opentlv::detail

#endif /* OPENTLV_IO_DETAIL_DIAGNOSTIC_ACCESS_HPP */
