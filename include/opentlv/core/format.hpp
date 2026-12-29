// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_FORMAT_HPP
#define OPENTLV_CORE_FORMAT_HPP

#include "opentlv/core/bytes.hpp"
#include "opentlv/core/format.h"
#include "opentlv/core/formats/ber.h"
#include "opentlv/core/formats/fixed.hpp"
#include "opentlv/core/length.hpp"
#include "opentlv/core/structure.hpp"
#include <memory>
#include <optional>

namespace opentlv {

enum class format_capability : unsigned {
    decode = OPENTLV_FORMAT_CAPABILITY_DECODE,
    classify = OPENTLV_FORMAT_CAPABILITY_CLASSIFY,
    measure = OPENTLV_FORMAT_CAPABILITY_MEASURE,
    emit = OPENTLV_FORMAT_CAPABILITY_EMIT,
    structural_read = OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ,
    measured_begin = OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN,
    unmeasured_begin = OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN,
    size_preserving = OPENTLV_FORMAT_CAPABILITY_SIZE_PRESERVING
};

OPENTLV_NODISCARD constexpr format_capability operator|(format_capability left,
                                                        format_capability right) noexcept
{
    return static_cast<format_capability>(static_cast<unsigned>(left) |
                                          static_cast<unsigned>(right));
}

using framing = opentlv_framing_t;
using measurement = opentlv_measurement_t;
using format_diagnostic = opentlv_format_diagnostic_t;

enum class form { definite = OPENTLV_FORM_DEFINITE, indefinite = OPENTLV_FORM_INDEFINITE };

struct decoded {
    opentlv::framing framing{};
    element_view element{};
    length_view length{};
    opentlv::form form{};
};

namespace detail {

OPENTLV_NODISCARD constexpr bool valid_format_kind(kind role) noexcept
{
    return role == kind::primitive || role == kind::constructed;
}

OPENTLV_NODISCARD constexpr bool valid_form(form value) noexcept
{
    return value == form::definite || value == form::indefinite;
}

OPENTLV_NODISCARD inline result invalid_format_argument(format_diagnostic *diagnostic) noexcept
{
    if (diagnostic) {
        *diagnostic = {};
        diagnostic->result = OPENTLV_ERR_INVALID_ARG;
    }
    return result::invalid_arg;
}

OPENTLV_NODISCARD inline std::optional<kind> optional_kind(const opentlv_kind_t *role) noexcept
{
    return role ? std::optional<kind>{from_c(*role)} : std::nullopt;
}

template<format_capability Capabilities, typename Policy> struct format_policy {
    static constexpr unsigned flags = static_cast<unsigned>(Capabilities);
    static constexpr opentlv_format_ops_t operations() noexcept
    {
        opentlv_format_ops_t table{};
        table.validate = [](const void *context) noexcept {
            const auto &policy = *static_cast<const Policy *>(context);
            static_assert(noexcept(policy.validate()));
            return to_c(policy.validate());
        };
        if constexpr (flags & OPENTLV_FORMAT_CAPABILITY_CLASSIFY) {
            table.classify = [](const void *context, const opentlv_tag_t *tag,
                                opentlv_kind_t *out) noexcept {
                const auto &policy = *static_cast<const Policy *>(context);
                auto role = static_cast<kind>(-1);
                static_assert(noexcept(policy.classify(from_c(*tag), role)));
                const auto code = policy.classify(from_c(*tag), role);
                if (code == result::ok && valid_format_kind(role)) {
                    *out = to_c(role);
                }
                return to_c(code);
            };
        }
        if constexpr (flags & OPENTLV_FORMAT_CAPABILITY_DECODE) {
            table.decode = [](const void *context, const std::uint8_t *input, std::size_t size,
                              framing *out, format_diagnostic *diag) noexcept {
                const auto &policy = *static_cast<const Policy *>(context);
                static_assert(noexcept(policy.decode(byte_view{input, size}, *out, diag)));
                return to_c(policy.decode(byte_view{input, size}, *out, diag));
            };
        }
        if constexpr (flags & OPENTLV_FORMAT_CAPABILITY_MEASURE) {
            table.measure = [](const void *context, const opentlv_tag_t *tag, logical_size value,
                               const opentlv_kind_t *role, measurement *out) noexcept {
                const auto &policy = *static_cast<const Policy *>(context);
                static_assert(
                    noexcept(policy.measure(from_c(*tag), value, optional_kind(role), *out)));
                return to_c(policy.measure(from_c(*tag), value, optional_kind(role), *out));
            };
        }
        if constexpr (flags & OPENTLV_FORMAT_CAPABILITY_EMIT) {
            table.emit = [](const void *context, const opentlv_tag_t *tag,
                            const opentlv_kind_t *role, const measurement *sizes,
                            std::uint8_t *prefix, std::size_t prefix_size, std::uint8_t *trailer,
                            std::size_t trailer_size, std::size_t *lead,
                            std::size_t *tail) noexcept {
                const auto &policy = *static_cast<const Policy *>(context);
                const mutable_byte_view first{prefix, prefix_size};
                const mutable_byte_view last{trailer, trailer_size};
                static_assert(noexcept(policy.emit(from_c(*tag), optional_kind(role), *sizes, first,
                                                   last, *lead, *tail)));
                return to_c(policy.emit(from_c(*tag), optional_kind(role), *sizes, first, last,
                                        *lead, *tail));
            };
        }
        return table;
    }

    inline static constexpr auto callbacks = operations();
};
} // namespace detail

/** Copyable descriptor. The default handle is uninitialized. Successful init
 * replaces it. A custom policy and its immutable configuration must outlive
 * every copy at the same address.
 */
class format {
public:
    /** Select BER with owned inclusive limits. Link OpenTLV::ber. */
    OPENTLV_NODISCARD result
    init_ber(const opentlv_ber_limits_t &limits = opentlv_ber_default_limits()) noexcept
    {
        return from_c(opentlv_format_init_ber(&native_, &limits));
    }

    OPENTLV_NODISCARD result init(const fixed_format &settings) noexcept
    {
        const auto fixed = to_c(settings);
        return from_c(opentlv_format_init_fixed(&native_, &fixed));
    }

    template<format_capability Capabilities, typename Policy>
    OPENTLV_NODISCARD result init(Policy &policy) noexcept
    {
        return from_c(opentlv_format_init(&native_, static_cast<unsigned>(Capabilities),
                                          &detail::format_policy<Capabilities, Policy>::callbacks,
                                          std::addressof(policy)));
    }

    template<format_capability Capabilities, typename Policy> result init(const Policy &&) = delete;

    /** Immutable native descriptor for C interoperability. */
    OPENTLV_NODISCARD const opentlv_format_t &native() const noexcept { return native_; }

    OPENTLV_NODISCARD bool supports(format_capability flags) const noexcept
    {
        const auto requested = static_cast<unsigned>(flags);
        return requested && (native_.capabilities & requested) == requested;
    }

    OPENTLV_NODISCARD result decode(byte_view input, decoded &out,
                                    format_diagnostic *diag = nullptr) const noexcept
    {
        opentlv_decoded_t candidate;
        const auto code = opentlv_format_decode(&native_, input.data, input.size, &candidate, diag);
        if (code == OPENTLV_OK) {
            out = {candidate.framing, from_c(candidate.element), from_c(candidate.length),
                   static_cast<form>(candidate.form)};
        }
        return from_c(code);
    }

    OPENTLV_NODISCARD result decode(byte_view input, decoded &out, opentlv_read_frame_t *scratch,
                                    std::size_t capacity,
                                    format_diagnostic *diag = nullptr) const noexcept
    {
        opentlv_decoded_t item;
        const auto code = opentlv_format_decode_with_workspace(&native_, input.data, input.size,
                                                               scratch, capacity, &item, diag);
        if (code == OPENTLV_OK) {
            out = {item.framing, from_c(item.element), from_c(item.length),
                   static_cast<form>(item.form)};
        }
        return from_c(code);
    }

    OPENTLV_NODISCARD result classify(tag_view tag, kind &role) const noexcept
    {
        const auto source = to_c(tag);
        opentlv_kind_t candidate;
        const auto code = opentlv_format_classify(&native_, &source, &candidate);
        if (code == OPENTLV_OK) {
            role = from_c(candidate);
        }
        return from_c(code);
    }

    OPENTLV_NODISCARD result measure(tag_view tag, logical_size value, measurement &out,
                                     std::optional<kind> role = std::nullopt) const noexcept
    {
        const auto requested = role.value_or(kind::primitive);
        if (!detail::valid_format_kind(requested)) {
            return result::invalid_arg;
        }
        const auto source = to_c(tag);
        const auto native_role = to_c(requested);
        return from_c(
            opentlv_format_measure(&native_, &source, value, role ? &native_role : nullptr, &out));
    }

    OPENTLV_NODISCARD result measure(tag_view tag, logical_size value, measurement &out,
                                     form framing_form,
                                     std::optional<kind> role = std::nullopt) const noexcept
    {
        if (!detail::valid_form(framing_form) ||
            !detail::valid_format_kind(role.value_or(kind::primitive))) {
            return result::invalid_arg;
        }
        const auto raw = to_c(tag);
        const auto native_role = to_c(role.value_or(kind::primitive));
        const auto option = static_cast<opentlv_form_t>(framing_form);
        return from_c(opentlv_format_measure_form(&native_, &raw, value,
                                                  role ? &native_role : nullptr, &option, &out));
    }

    OPENTLV_NODISCARD result measure_checked(const element_view &element, logical_size &total,
                                             form framing_form = form::definite,
                                             opentlv_read_frame_t *scratch = nullptr,
                                             std::size_t capacity = 0,
                                             std::optional<kind> role = std::nullopt,
                                             format_diagnostic *diagnostic = nullptr) const noexcept
    {
        if (!detail::valid_form(framing_form) ||
            !detail::valid_format_kind(role.value_or(kind::primitive))) {
            return detail::invalid_format_argument(diagnostic);
        }
        const auto source = to_c(element);
        const auto native_role = to_c(role.value_or(kind::primitive));
        const auto option = static_cast<opentlv_form_t>(framing_form);
        return from_c(opentlv_format_measure_checked(&native_, &source,
                                                     role ? &native_role : nullptr, &option,
                                                     scratch, capacity, &total, diagnostic));
    }

    OPENTLV_NODISCARD result encode(const element_view &element, mutable_byte_view output,
                                    std::size_t &written, form framing_form,
                                    opentlv_read_frame_t *scratch = nullptr,
                                    std::size_t capacity = 0,
                                    std::optional<kind> role = std::nullopt,
                                    format_diagnostic *diagnostic = nullptr) const noexcept
    {
        if (!detail::valid_form(framing_form) ||
            !detail::valid_format_kind(role.value_or(kind::primitive))) {
            return detail::invalid_format_argument(diagnostic);
        }
        const auto source = to_c(element);
        const auto native_role = to_c(role.value_or(kind::primitive));
        const auto option = static_cast<opentlv_form_t>(framing_form);
        return from_c(opentlv_format_encode_form(&native_, &source, role ? &native_role : nullptr,
                                                 &option, scratch, capacity, output.data,
                                                 output.size, &written, diagnostic));
    }

    OPENTLV_NODISCARD result encode(const element_view &element, mutable_byte_view output,
                                    std::size_t &written, std::optional<kind> role = std::nullopt,
                                    format_diagnostic *diagnostic = nullptr) const noexcept
    {
        const auto requested = role.value_or(kind::primitive);
        if (!detail::valid_format_kind(requested)) {
            if (diagnostic) {
                *diagnostic = {};
                diagnostic->result = OPENTLV_ERR_INVALID_ARG;
            }
            return result::invalid_arg;
        }
        const auto source = to_c(element);
        const auto native_role = to_c(requested);
        return from_c(opentlv_format_encode(&native_, &source, role ? &native_role : nullptr,
                                            output.data, output.size, &written, diagnostic));
    }

private:
    opentlv_format_t native_{};
};

} // namespace opentlv

#endif /* OPENTLV_CORE_FORMAT_HPP */
