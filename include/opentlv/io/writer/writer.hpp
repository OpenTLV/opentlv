// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_WRITER_WRITER_HPP
#define OPENTLV_IO_WRITER_WRITER_HPP

#include "opentlv/core/bytes.hpp"
#include "opentlv/core/diagnostic.hpp"
#include "opentlv/core/formats/fixed.hpp"
#include "opentlv/io/writer/writer.h"

namespace opentlv {

/** Encode one element and set written to its encoded size. Short output
 * sets written to the required size. Other errors preserve written.
 * Every error preserves the destination bytes.
 * Keep source bytes disjoint from the destination range and store the
 * count and optional diagnostic separately from all buffers and inputs.
 */
[[nodiscard]] inline result write(const fixed_format &format, mutable_byte_view output,
                                  const element_view &element, std::size_t &written,
                                  diagnostic *details = nullptr) noexcept
{
    const auto config = to_c(format);
    const auto source = to_c(element);
    if (!details) {
        return from_c(opentlv_element_write_with_diagnostic(output.data, output.size, &config,
                                                            &source, &written, nullptr));
    }
    opentlv_diagnostic_t diagnostic;
    const auto code = opentlv_element_write_with_diagnostic(output.data, output.size, &config,
                                                            &source, &written, &diagnostic);
    *details = from_c(diagnostic);
    return from_c(code);
}

/** A non-copyable cursor borrowing a writable buffer. */
class writer {
public:
    writer() noexcept = default;
    writer(const writer &) = delete;
    writer &operator=(const writer &) = delete;

    /** Copy the format and borrow output. Failure preserves the current stream. */
    [[nodiscard]] result init(const fixed_format &format, mutable_byte_view output) noexcept
    {
        const auto config = to_c(format);
        return from_c(opentlv_writer_init(&cursor_, output.data, output.size, &config));
    }

    /** Append one element. Before the first successful init, return invalid_arg.
     * Keep the source disjoint from the range
     * being written and the diagnostic outside the cursor, element and buffers.
     * Failure preserves the position and bytes.
     */
    [[nodiscard]] result write(const element_view &element, diagnostic *details = nullptr) noexcept
    {
        // A successfully initialized Fixed TLV format has a nonzero tag width.
        if (cursor_.format.identifier.size == 0) {
            if (details) {
                *details = {result::invalid_arg};
            }
            return result::invalid_arg;
        }
        const auto source = to_c(element);
        if (!details) {
            return from_c(opentlv_writer_write_with_diagnostic(&cursor_, &source, nullptr));
        }
        opentlv_diagnostic_t diagnostic;
        const auto code = opentlv_writer_write_with_diagnostic(&cursor_, &source, &diagnostic);
        *details = from_c(diagnostic);
        return from_c(code);
    }

    [[nodiscard]] std::size_t position() const noexcept { return cursor_.pos; }
    [[nodiscard]] fixed_format format() const noexcept { return from_c(cursor_.format); }

private:
    opentlv_writer_t cursor_{};
};

} // namespace opentlv

#endif /* OPENTLV_IO_WRITER_WRITER_HPP */
