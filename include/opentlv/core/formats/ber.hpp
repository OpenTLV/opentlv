// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_FORMATS_BER_HPP
#define OPENTLV_CORE_FORMATS_BER_HPP

#include "opentlv/core/format.hpp"
#include "opentlv/core/formats/ber.h"

namespace opentlv::ber {

using limits = opentlv_ber_limits_t;

enum class tag_class {
    universal = OPENTLV_BER_CLASS_UNIVERSAL,
    application = OPENTLV_BER_CLASS_APPLICATION,
    context_specific = OPENTLV_BER_CLASS_CONTEXT_SPECIFIC,
    private_ = OPENTLV_BER_CLASS_PRIVATE
};

struct identifier {
    tag_view raw{};
    ber::tag_class tag_class{};
    opentlv::kind kind{};
};

OPENTLV_NODISCARD inline limits default_limits() noexcept
{
    return opentlv_ber_default_limits();
}

/** Initialize a generic descriptor with owned BER limits. Link OpenTLV::ber. */
OPENTLV_NODISCARD inline result init(format &descriptor,
                                     const limits &settings = default_limits()) noexcept
{
    opentlv_format_t native;
    const auto code = opentlv_format_init_ber(&native, &settings);
    if (code == OPENTLV_OK) {
        descriptor = format::from_native(native);
    }
    return from_c(code);
}

OPENTLV_NODISCARD inline result identifier_read(const limits &settings, byte_view input,
                                                identifier &out,
                                                format_diagnostic *diag = nullptr) noexcept
{
    opentlv_ber_identifier_t id;
    const auto code = opentlv_ber_identifier_read(&settings, input.data, input.size, &id, diag);
    if (code == OPENTLV_OK) {
        out = {from_c(id.raw), static_cast<tag_class>(id.tag_class), from_c(id.kind)};
    }
    return from_c(code);
}

OPENTLV_NODISCARD inline result identifier_number(const limits &settings, tag_view raw,
                                                  std::uint64_t &number,
                                                  format_diagnostic *diag = nullptr) noexcept
{
    return from_c(opentlv_ber_identifier_number(&settings, to_c(raw), &number, diag));
}

namespace detail {
constexpr bool valid_identifier_options(tag_class cls, kind role) noexcept
{
    return cls >= tag_class::universal && cls <= tag_class::private_ &&
           opentlv::detail::valid_format_kind(role);
}
} // namespace detail

OPENTLV_NODISCARD inline result identifier_measure(const limits &settings, tag_class cls, kind role,
                                                   std::uint64_t number, std::size_t &size) noexcept
{
    if (!detail::valid_identifier_options(cls, role)) {
        return result::invalid_arg;
    }
    return from_c(opentlv_ber_identifier_measure(&settings, static_cast<opentlv_ber_class_t>(cls),
                                                 to_c(role), number, &size));
}

OPENTLV_NODISCARD inline result identifier_encode(const limits &settings, tag_class cls, kind role,
                                                  std::uint64_t number, mutable_byte_view output,
                                                  std::size_t &written,
                                                  format_diagnostic *diag = nullptr) noexcept
{
    if (!detail::valid_identifier_options(cls, role)) {
        const auto code =
            (!output.data && output.size) ? OPENTLV_ERR_NULL_ARG : OPENTLV_ERR_INVALID_ARG;
        if (diag) {
            *diag = {};
            diag->result = code;
        }
        return from_c(code);
    }
    return from_c(opentlv_ber_identifier_encode(&settings, static_cast<opentlv_ber_class_t>(cls),
                                                to_c(role), number, output.data, output.size,
                                                &written, diag));
}

OPENTLV_NODISCARD inline result length_read(byte_view input, std::uint64_t &count,
                                            std::size_t &consumed,
                                            format_diagnostic *diag = nullptr) noexcept
{
    return from_c(opentlv_ber_length_read(input.data, input.size, &count, &consumed, diag));
}

OPENTLV_NODISCARD inline result length_measure(std::uint64_t count, std::size_t &size) noexcept
{
    return from_c(opentlv_ber_length_measure(count, &size));
}

OPENTLV_NODISCARD inline result length_encode(std::uint64_t count, mutable_byte_view output,
                                              std::size_t &written,
                                              format_diagnostic *diag = nullptr) noexcept
{
    return from_c(opentlv_ber_length_encode(count, output.data, output.size, &written, diag));
}

} // namespace opentlv::ber

#endif /* OPENTLV_CORE_FORMATS_BER_HPP */
