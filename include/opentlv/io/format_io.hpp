// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_FORMAT_IO_HPP
#define OPENTLV_IO_FORMAT_IO_HPP

#include "opentlv/core/format.hpp"
#include "opentlv/io/format_io.h"

namespace opentlv {

using read_frame = opentlv_read_frame_t;
using write_frame = opentlv_write_frame_t;

// Inline member definitions bind to the cursor symbols of their own mode.
#ifdef OPENTLV_LINKED_FORMAT_IO
inline namespace linked_format_io {
#endif

class format_reader {
public:
    OPENTLV_NODISCARD result init(const format &settings, byte_view input) noexcept
    {
        return from_c(
            opentlv_format_reader_init(&cursor_, input.data, input.size, &settings.native()));
    }

    OPENTLV_NODISCARD result init(const format &settings, byte_view input, read_frame *scratch,
                                  std::size_t capacity) noexcept
    {
        return from_c(opentlv_format_reader_init_workspace(&cursor_, input.data, input.size,
                                                           &settings.native(), scratch, capacity));
    }

    OPENTLV_NODISCARD result extend(std::size_t size) noexcept
    {
        return from_c(opentlv_format_reader_extend(&cursor_, size));
    }

    OPENTLV_NODISCARD result next(decoded &item, format_diagnostic *diagnostic = nullptr) noexcept
    {
        opentlv_decoded_t native;
        const auto code = opentlv_format_reader_next(&cursor_, &native, diagnostic);
        if (code == OPENTLV_OK) {
            item = {native.framing, from_c(native.element), from_c(native.length),
                    static_cast<form>(native.form)};
        }
        return from_c(code);
    }

    OPENTLV_NODISCARD std::size_t position() const noexcept { return cursor_.pos; }

private:
    opentlv_format_reader_t cursor_{};
};

class format_writer {
public:
    format_writer() noexcept = default;
    format_writer(const format_writer &) = delete;
    format_writer &operator=(const format_writer &) = delete;

    OPENTLV_NODISCARD result init(const format &settings, mutable_byte_view output) noexcept
    {
        return from_c(
            opentlv_format_writer_init(&cursor_, output.data, output.size, &settings.native()));
    }

    OPENTLV_NODISCARD result init(const format &settings, mutable_byte_view output,
                                  read_frame *scratch, std::size_t capacity) noexcept
    {
        return from_c(opentlv_format_writer_init_workspace(&cursor_, output.data, output.size,
                                                           &settings.native(), scratch, capacity));
    }

    OPENTLV_NODISCARD result extend(std::size_t capacity) noexcept
    {
        return from_c(opentlv_format_writer_extend(&cursor_, capacity));
    }

    OPENTLV_NODISCARD result write(const element_view &element, form framing_form,
                                   format_diagnostic *diagnostic = nullptr) noexcept
    {
        if (!detail::valid_form(framing_form)) {
            return detail::invalid_format_argument(diagnostic);
        }
        const auto native = to_c(element);
        const auto option = static_cast<opentlv_form_t>(framing_form);
        return from_c(opentlv_format_writer_write_form(&cursor_, &native, &option, diagnostic));
    }

    OPENTLV_NODISCARD result write(const element_view &element,
                                   format_diagnostic *diagnostic = nullptr) noexcept
    {
        const auto native = to_c(element);
        return from_c(opentlv_format_writer_write(&cursor_, &native, diagnostic));
    }

    OPENTLV_NODISCARD std::size_t position() const noexcept { return cursor_.pos; }

private:
    opentlv_format_writer_t cursor_{};
};

class format_tree_reader {
public:
    format_tree_reader() noexcept = default;
    format_tree_reader(const format_tree_reader &) = delete;
    format_tree_reader &operator=(const format_tree_reader &) = delete;

    OPENTLV_NODISCARD result init(const format &settings, byte_view input, read_frame *frames,
                                  std::size_t capacity, const classifier *policy = nullptr) noexcept
    {
        const auto native = policy ? to_c(*policy) : opentlv_classifier_t{};
        return from_c(
            opentlv_format_tree_reader_init(&cursor_, input.data, input.size, &settings.native(),
                                            policy ? &native : nullptr, frames, capacity));
    }

    OPENTLV_NODISCARD result init(const format &settings, byte_view input, read_frame *frames,
                                  std::size_t capacity, read_frame *scratch,
                                  std::size_t scratch_capacity,
                                  const classifier *policy = nullptr) noexcept
    {
        const auto native = policy ? to_c(*policy) : opentlv_classifier_t{};
        return from_c(opentlv_format_tree_reader_init_workspace(
            &cursor_, input.data, input.size, &settings.native(), policy ? &native : nullptr,
            frames, capacity, scratch, scratch_capacity));
    }

    OPENTLV_NODISCARD result extend(std::size_t size) noexcept
    {
        return from_c(opentlv_format_tree_reader_extend(&cursor_, size));
    }

    /** Source observation for the last successful streaming event. */
    OPENTLV_NODISCARD decoded observation() const noexcept
    {
        const auto &item = cursor_.observation;
        return {item.framing, from_c(item.element), from_c(item.length),
                static_cast<form>(item.form)};
    }

    OPENTLV_NODISCARD result next(event &item, format_diagnostic *diagnostic = nullptr) noexcept
    {
        opentlv_event_t native;
        const auto code = opentlv_format_tree_reader_next(&cursor_, &native, diagnostic);
        if (code == OPENTLV_OK) {
            item = from_c(native);
        }
        return from_c(code);
    }

    OPENTLV_NODISCARD result skip(format_diagnostic *diagnostic = nullptr) noexcept
    {
        return from_c(opentlv_format_tree_reader_skip_diagnostic(&cursor_, diagnostic));
    }
    OPENTLV_NODISCARD std::size_t position() const noexcept { return cursor_.input.pos; }
    OPENTLV_NODISCARD std::size_t depth() const noexcept { return cursor_.depth; }

private:
    opentlv_format_tree_reader_t cursor_{};
};

class format_tree_writer {
public:
    format_tree_writer() noexcept = default;
    format_tree_writer(const format_tree_writer &) = delete;
    format_tree_writer &operator=(const format_tree_writer &) = delete;

    OPENTLV_NODISCARD result init(const format &settings, mutable_byte_view output,
                                  write_frame *frames, std::size_t capacity,
                                  const classifier *policy = nullptr) noexcept
    {
        const auto native = policy ? to_c(*policy) : opentlv_classifier_t{};
        return from_c(
            opentlv_format_tree_writer_init(&cursor_, output.data, output.size, &settings.native(),
                                            policy ? &native : nullptr, frames, capacity));
    }

    OPENTLV_NODISCARD result write(const event &item,
                                   std::optional<logical_size> value_size = std::nullopt,
                                   format_diagnostic *diagnostic = nullptr) noexcept
    {
        if (item.kind != event_kind::begin && item.kind != event_kind::element &&
            item.kind != event_kind::end) {
            if (diagnostic) {
                *diagnostic = {};
                diagnostic->result = OPENTLV_ERR_INVALID_ARG;
            }
            return result::invalid_arg;
        }
        const auto native = to_c(item);
        return from_c(opentlv_format_tree_writer_write(
            &cursor_, &native, value_size ? &*value_size : nullptr, diagnostic));
    }

    OPENTLV_NODISCARD result write(const event &item, form framing_form,
                                   std::optional<logical_size> value_size = std::nullopt,
                                   format_diagnostic *diagnostic = nullptr) noexcept
    {
        if (!detail::valid_form(framing_form) ||
            (item.kind != event_kind::begin && item.kind != event_kind::element &&
             item.kind != event_kind::end)) {
            return detail::invalid_format_argument(diagnostic);
        }
        const auto native = to_c(item);
        const auto option = static_cast<opentlv_form_t>(framing_form);
        return from_c(opentlv_format_tree_writer_write_form(
            &cursor_, &native, &option, value_size ? &*value_size : nullptr, diagnostic));
    }

    OPENTLV_NODISCARD result extend(std::size_t capacity) noexcept
    {
        return from_c(opentlv_format_tree_writer_extend(&cursor_, capacity));
    }

    OPENTLV_NODISCARD result finish() const noexcept
    {
        return from_c(opentlv_format_tree_writer_finish(&cursor_));
    }
    OPENTLV_NODISCARD std::size_t position() const noexcept { return cursor_.output.pos; }
    OPENTLV_NODISCARD std::size_t depth() const noexcept { return cursor_.depth; }

private:
    opentlv_format_tree_writer_t cursor_{};
};
#ifdef OPENTLV_LINKED_FORMAT_IO
} // namespace linked_format_io
#endif
} // namespace opentlv

#endif /* OPENTLV_IO_FORMAT_IO_HPP */
