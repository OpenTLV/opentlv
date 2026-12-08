// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_WRITER_TREE_WRITER_HPP
#define OPENTLV_IO_WRITER_TREE_WRITER_HPP

#include "opentlv/core/bytes.hpp"
#include "opentlv/core/diagnostic.hpp"
#include "opentlv/core/formats/fixed.hpp"
#include "opentlv/core/structure.hpp"
#include "opentlv/io/writer/tree_writer.h"
#include <cstddef>

namespace opentlv::io {

/** Encodes structural events into a borrowed output buffer using a
 * caller-owned workspace. It cannot be copied or moved because the output
 * and workspace belong to one cursor.
 */
class tree_writer {
public:
    tree_writer() noexcept = default;
    tree_writer(const tree_writer &) = delete;
    tree_writer &operator=(const tree_writer &) = delete;

    /** Borrow the output and workspace, copy the format and classifier, and
     * start an empty stream. Keep the classifier's policy alive. Failure
     * preserves the current stream, position and all bytes and frames.
     */
    [[nodiscard]] core::result init(const core::fixed_format &format,
                                    core::mutable_byte_view output,
                                    const core::classifier &classifier,
                                    core::frame_workspace workspace) noexcept
    {
        const auto config = core::to_c(format);
        const auto policy = core::to_c(classifier);
        return core::from_c(tlv_tree_writer_init(&cursor_, output.data, output.size, &config,
                                                 &policy, workspace.data, workspace.size));
    }

    /** Append one event. BEGIN reserves a header, ELEMENT appends a primitive
     * and END fills the innermost reserved length. Only the kind and, for
     * BEGIN and ELEMENT, the element are used. Before the first successful
     * init, return invalid_arg. Failure preserves the position, frames and
     * bytes. Keep source bytes disjoint from the range being written, and the
     * diagnostic outside the cursor, event and buffers.
     */
    [[nodiscard]] core::result write(const core::event &event,
                                     core::diagnostic *details = nullptr) noexcept
    {
        if (!initialized()) {
            if (details) {
                *details = {core::result::invalid_arg};
            }
            return core::result::invalid_arg;
        }
        const auto source = core::to_c(event);
        if (!details) {
            return core::from_c(tlv_tree_writer_write_with_diagnostic(&cursor_, &source, nullptr));
        }
        tlv_diagnostic_t diagnostic;
        const auto code = tlv_tree_writer_write_with_diagnostic(&cursor_, &source, &diagnostic);
        *details = core::from_c(diagnostic);
        return core::from_c(code);
    }

    /** Return ok when every BEGIN has closed, or invalid_arg while an element
     * is open or before the first successful init. The check changes nothing.
     */
    [[nodiscard]] core::result finish() const noexcept
    {
        if (!initialized()) {
            return core::result::invalid_arg;
        }
        return core::from_c(tlv_tree_writer_finish(&cursor_));
    }

    /** Bytes written, including reserved headers of open elements. */
    [[nodiscard]] std::size_t position() const noexcept { return cursor_.pos; }

    /** Number of open constructed elements. */
    [[nodiscard]] std::size_t depth() const noexcept { return cursor_.depth; }

    [[nodiscard]] core::fixed_format format() const noexcept
    {
        return core::from_c(cursor_.format);
    }

private:
    // A successful initialization always stores a classifier callback.
    [[nodiscard]] bool initialized() const noexcept
    {
        return cursor_.classifier.classify != nullptr;
    }

    tlv_tree_writer_t cursor_{};
};

} // namespace opentlv::io

#endif /* OPENTLV_IO_WRITER_TREE_WRITER_HPP */
