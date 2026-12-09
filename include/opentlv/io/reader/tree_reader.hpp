// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_READER_TREE_READER_HPP
#define OPENTLV_IO_READER_TREE_READER_HPP

#include "opentlv/core/bytes.hpp"
#include "opentlv/core/diagnostic.hpp"
#include "opentlv/core/formats/fixed.hpp"
#include "opentlv/core/structure.hpp"
#include "opentlv/io/reader/tree_reader.h"
#include <cstddef>

namespace opentlv {

/** A depth-first cursor over borrowed input and a caller-owned workspace.
 * It cannot be copied or moved because the workspace belongs to one cursor.
 * Keep the input bytes alive and unchanged while using the cursor or any
 * published event.
 */
class tree_reader {
public:
    tree_reader() noexcept = default;
    tree_reader(const tree_reader &) = delete;
    tree_reader &operator=(const tree_reader &) = delete;

    /** Borrow the input and workspace, copy the format and classifier, and
     * start at byte zero with no element open. Keep the classifier's policy
     * alive. Failure preserves the current stream, position and workspace.
     */
    [[nodiscard]] result init(const fixed_format &format, byte_view input,
                              const classifier &classifier, frame_workspace workspace) noexcept
    {
        const auto config = to_c(format);
        const auto policy = to_c(classifier);
        return from_c(opentlv_tree_reader_init(&cursor_, input.data, input.size, &config, &policy,
                                               workspace.data, workspace.size));
    }

    /** Publish the next BEGIN, ELEMENT or END event. Before the first
     * successful init, return invalid_arg. End and errors preserve the event,
     * position and workspace. A supplied diagnostic is refreshed on every call.
     * Store the event and diagnostic outside the input, cursor and workspace.
     */
    [[nodiscard]] result next(event &event, diagnostic *details = nullptr) noexcept
    {
        if (!initialized()) {
            if (details) {
                *details = {result::invalid_arg};
            }
            return result::invalid_arg;
        }
        opentlv_event_t native_event;
        opentlv_result_t code;
        if (details) {
            opentlv_diagnostic_t native_details;
            code =
                opentlv_tree_reader_next_with_diagnostic(&cursor_, &native_event, &native_details);
            *details = from_c(native_details);
        } else {
            code = opentlv_tree_reader_next_with_diagnostic(&cursor_, &native_event, nullptr);
        }
        if (code == OPENTLV_OK) {
            event = from_c(native_event);
        }
        return from_c(code);
    }

    /** Move to the end of the innermost open element. The next event is its
     * END. Without an open element, return invalid_arg and keep the position.
     */
    [[nodiscard]] result skip() noexcept { return from_c(opentlv_tree_reader_skip(&cursor_)); }

    /** Offset of the next element, or of the end of the innermost open value. */
    [[nodiscard]] std::size_t position() const noexcept { return cursor_.pos; }

    /** Number of open constructed elements. */
    [[nodiscard]] std::size_t depth() const noexcept { return cursor_.depth; }

    [[nodiscard]] fixed_format format() const noexcept { return from_c(cursor_.format); }

private:
    // A successful initialization always stores a classifier callback.
    [[nodiscard]] bool initialized() const noexcept
    {
        return cursor_.classifier.classify != nullptr;
    }

    opentlv_tree_reader_t cursor_{};
};

} // namespace opentlv

#endif /* OPENTLV_IO_READER_TREE_READER_HPP */
