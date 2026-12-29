// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_DOCUMENT_HPP
#define OPENTLV_DOCUMENT_DOCUMENT_HPP

#include "opentlv/core/bytes.hpp"
#include "opentlv/core/format.hpp"
#include "opentlv/core/structure.hpp"
#include "opentlv/document/encode.h"
#include "opentlv/document/import.h"
#include <cstdint>
#include <memory>

namespace opentlv {

/** Borrowed identity issued by a mutable document. A default handle is null. */
class document_node {
public:
    constexpr document_node() noexcept = default;
    OPENTLV_NODISCARD constexpr explicit operator bool() const noexcept { return node_ != nullptr; }

private:
    friend class document;
    friend class const_document_node;
    const opentlv_document_node_t *node_ = nullptr;
};

/** Read-only identity. Copies and conversions borrow the same node. */
class const_document_node {
public:
    constexpr const_document_node() noexcept = default;
    constexpr const_document_node(document_node node) noexcept : node_(node.node_) {}
    OPENTLV_NODISCARD constexpr explicit operator bool() const noexcept { return node_ != nullptr; }

private:
    friend class document;
    friend constexpr bool operator==(const_document_node, const_document_node) noexcept;
    const opentlv_document_node_t *node_ = nullptr;
};

OPENTLV_NODISCARD constexpr bool operator==(const_document_node left,
                                            const_document_node right) noexcept
{
    return left.node_ == right.node_;
}

OPENTLV_NODISCARD constexpr bool operator!=(const_document_node left,
                                            const_document_node right) noexcept
{
    return !(left == right);
}

/** Owns one C document. Node handles and byte views follow the tree through a move.
 * Keep allocator and classifier contexts alive at their original addresses until destruction.
 */
class document {
public:
    document() noexcept = default;
    document(const document &) = delete;
    document &operator=(const document &) = delete;
    document(document &&) noexcept = default;
    document &operator=(document &&) noexcept = default;

    OPENTLV_NODISCARD explicit operator bool() const noexcept { return tree_ != nullptr; }

    /** Replace out with an empty tree on success. Failure preserves out and its borrows. */
    OPENTLV_NODISCARD static result create(const opentlv_document_options_t &options,
                                           document &out) noexcept
    {
        opentlv_document_t *tree = nullptr;
        const auto status = opentlv_document_create(&options, &tree);
        if (status == OPENTLV_OK) {
            out.tree_.reset(tree);
        }
        return from_c(status);
    }

    /** Acquire a tree from a complete buffer. Input and disjoint frames are borrowed for
     * the call. A failed parse leaves the previous tree and its borrows live.
     */
    OPENTLV_NODISCARD static result parse(const opentlv_document_options_t &options,
                                          byte_view input, frame_workspace frames,
                                          document &out) noexcept
    {
        opentlv_document_t *tree = nullptr;
        const auto status = opentlv_document_parse(&options, input.data, input.size, frames.data,
                                                   frames.size, &tree);
        if (status == OPENTLV_OK) {
            out.tree_.reset(tree);
        }
        return from_c(status);
    }

    OPENTLV_NODISCARD static result create_format(const opentlv_document_format_options_t &options,
                                                  document &out) noexcept
    {
        opentlv_document_t *tree = nullptr;
        const auto status = opentlv_document_create_format(&options, &tree);
        if (status == OPENTLV_OK) {
            out.tree_.reset(tree);
        }
        return from_c(status);
    }

    OPENTLV_NODISCARD static result parse(const opentlv_document_format_options_t &options,
                                          byte_view input, opentlv_read_frame_t *frames,
                                          std::size_t capacity, document &out) noexcept
    {
        opentlv_document_t *tree = nullptr;
        const auto status = opentlv_document_parse_format(&options, input.data, input.size, frames,
                                                          capacity, &tree);
        if (status == OPENTLV_OK) {
            out.tree_.reset(tree);
        }
        return from_c(status);
    }

    /** First direct child, or first root for a null parent. */
    OPENTLV_NODISCARD result first_child(document_node parent, document_node &out) noexcept
    {
        return call(opentlv_document_first_child, parent.node_, &out.node_);
    }

    OPENTLV_NODISCARD result first_child(const_document_node parent,
                                         const_document_node &out) const noexcept
    {
        return call(opentlv_document_first_child, parent.node_, &out.node_);
    }

    /** Last direct child, or last root for a null parent. */
    OPENTLV_NODISCARD result last_child(document_node parent, document_node &out) noexcept
    {
        return call(opentlv_document_last_child, parent.node_, &out.node_);
    }

    OPENTLV_NODISCARD result last_child(const_document_node parent,
                                        const_document_node &out) const noexcept
    {
        return call(opentlv_document_last_child, parent.node_, &out.node_);
    }

    /** Next sibling, or null at the end of the sequence. */
    OPENTLV_NODISCARD result next_sibling(document_node node, document_node &out) noexcept
    {
        return call(opentlv_document_next_sibling, node.node_, &out.node_);
    }

    OPENTLV_NODISCARD result next_sibling(const_document_node node,
                                          const_document_node &out) const noexcept
    {
        return call(opentlv_document_next_sibling, node.node_, &out.node_);
    }

    /** Previous sibling, or null at the beginning of the sequence. */
    OPENTLV_NODISCARD result prev_sibling(document_node node, document_node &out) noexcept
    {
        return call(opentlv_document_prev_sibling, node.node_, &out.node_);
    }

    OPENTLV_NODISCARD result prev_sibling(const_document_node node,
                                          const_document_node &out) const noexcept
    {
        return call(opentlv_document_prev_sibling, node.node_, &out.node_);
    }

    /** Containing node, or null for a root. */
    OPENTLV_NODISCARD result parent(document_node node, document_node &out) noexcept
    {
        return call(opentlv_document_parent, node.node_, &out.node_);
    }

    OPENTLV_NODISCARD result parent(const_document_node node,
                                    const_document_node &out) const noexcept
    {
        return call(opentlv_document_parent, node.node_, &out.node_);
    }

    /** Find the next matching direct child. Null after starts at the first child. */
    OPENTLV_NODISCARD result find_child(document_node parent, document_node after, tag_view tag,
                                        document_node &out) noexcept
    {
        const auto native = to_c(tag);
        return call(opentlv_document_find_child, parent.node_, after.node_, &native, &out.node_);
    }

    OPENTLV_NODISCARD result find_child(const_document_node parent, const_document_node after,
                                        tag_view tag, const_document_node &out) const noexcept
    {
        const auto native = to_c(tag);
        return call(opentlv_document_find_child, parent.node_, after.node_, &native, &out.node_);
    }

    OPENTLV_NODISCARD result revision(std::uint64_t &out) const noexcept
    {
        return call(opentlv_document_revision, &out);
    }

    OPENTLV_NODISCARD result kind(const_document_node node, opentlv::kind &out) const noexcept
    {
        opentlv_kind_t native;
        const auto status = call(opentlv_document_kind, node.node_, &native);
        if (status == result::ok) {
            out = from_c(native);
        }
        return status;
    }

    OPENTLV_NODISCARD result node_form(const_document_node node, form &out) const noexcept
    {
        opentlv_form_t native;
        const auto status = call(opentlv_document_node_form, node.node_, &native);
        if (status == result::ok) {
            out = static_cast<form>(native);
        }
        return status;
    }

    OPENTLV_NODISCARD result set_form(document_node node, form value) noexcept
    {
        if (!detail::valid_form(value)) {
            return result::invalid_arg;
        }
        return call(opentlv_document_set_form, node.node_, static_cast<opentlv_form_t>(value));
    }

    /** Borrow the node's tag and primitive payload until the node is invalidated. */
    OPENTLV_NODISCARD result element(const_document_node node, element_view &out) const noexcept
    {
        opentlv_element_t native;
        const auto status = call(opentlv_document_element, node.node_, &native);
        if (status == result::ok) {
            out = from_c(native);
        }
        return status;
    }

    OPENTLV_NODISCARD result source_location(const_document_node node,
                                             opentlv_document_source_location_t &out) const noexcept
    {
        return call(opentlv_document_source_location, node.node_, &out);
    }

    OPENTLV_NODISCARD result source_span(const_document_node node,
                                         opentlv_document_source_span_t &out) const noexcept
    {
        return call(opentlv_document_source_span, node.node_, &out);
    }

    /** Insert before a sibling, or append when before is null. A null parent selects roots. */
    OPENTLV_NODISCARD result insert(document_node parent, document_node before,
                                    const element_view &element,
                                    document_node *out = nullptr) noexcept
    {
        const auto native = to_c(element);
        return call(opentlv_document_insert, parent.node_, before.node_, &native, output_node(out));
    }

    /** Replace a subtree at its current position. Inputs may borrow from that subtree. */
    OPENTLV_NODISCARD result replace(document_node node, const element_view &element,
                                     document_node *out = nullptr) noexcept
    {
        const auto native = to_c(element);
        return call(opentlv_document_replace, node.node_, &native, output_node(out));
    }

    OPENTLV_NODISCARD result erase(document_node node) noexcept
    {
        return call(opentlv_document_erase, node.node_);
    }

    /** Insert a constructed node with the sequence of children encoded in its value. */
    OPENTLV_NODISCARD result insert_constructed(document_node parent, document_node before,
                                                const element_view &element, frame_workspace frames,
                                                document_node *out = nullptr) noexcept
    {
        const auto native = to_c(element);
        return call(opentlv_document_insert_constructed, parent.node_, before.node_, &native,
                    frames.data, frames.size, output_node(out));
    }

    OPENTLV_NODISCARD result replace_constructed(document_node node, const element_view &element,
                                                 frame_workspace frames,
                                                 document_node *out = nullptr) noexcept
    {
        const auto native = to_c(element);
        return call(opentlv_document_replace_constructed, node.node_, &native, frames.data,
                    frames.size, output_node(out));
    }

    /** Insert exactly one encoded element, including its descendants. */
    OPENTLV_NODISCARD result insert_subtree(document_node parent, document_node before,
                                            byte_view input, frame_workspace frames,
                                            document_node *out = nullptr) noexcept
    {
        return call(opentlv_document_insert_subtree, parent.node_, before.node_, input.data,
                    input.size, frames.data, frames.size, output_node(out));
    }

    /** Measure a subtree, or all roots when node is null, in the destination format. */
    OPENTLV_NODISCARD result measure(const_document_node node, const fixed_format &format,
                                     std::size_t &size) const noexcept
    {
        const auto native = to_c(format);
        return call(opentlv_document_measure, node.node_, &native, &size);
    }

    /** Encode the selection. A short buffer receives no bytes and written gives the required size. */
    OPENTLV_NODISCARD result encode(const_document_node node, const fixed_format &format,
                                    mutable_byte_view output, frame_workspace frames,
                                    std::size_t &written) const noexcept
    {
        const auto native = to_c(format);
        return call(opentlv_document_encode, node.node_, &native, output.data, output.size,
                    frames.data, frames.size, &written);
    }

    OPENTLV_NODISCARD result insert_constructed(document_node parent, document_node before,
                                                const element_view &element,
                                                opentlv_read_frame_t *frames, std::size_t capacity,
                                                document_node *out = nullptr) noexcept
    {
        const auto native = to_c(element);
        return call(opentlv_document_insert_constructed_format, parent.node_, before.node_, &native,
                    frames, capacity, output_node(out));
    }

    OPENTLV_NODISCARD result replace_constructed(document_node node, const element_view &element,
                                                 opentlv_read_frame_t *frames, std::size_t capacity,
                                                 document_node *out = nullptr) noexcept
    {
        const auto native = to_c(element);
        return call(opentlv_document_replace_constructed_format, node.node_, &native, frames,
                    capacity, output_node(out));
    }

    OPENTLV_NODISCARD result insert_subtree(document_node parent, document_node before,
                                            byte_view input, opentlv_read_frame_t *frames,
                                            std::size_t capacity,
                                            document_node *out = nullptr) noexcept
    {
        return call(opentlv_document_insert_subtree_format, parent.node_, before.node_, input.data,
                    input.size, frames, capacity, output_node(out));
    }

    OPENTLV_NODISCARD result requirements(const_document_node node, const format *dest,
                                          opentlv_document_requirements_t &out) const noexcept
    {
        return call(opentlv_document_requirements, node.node_, dest ? &dest->native() : nullptr,
                    &out);
    }

    OPENTLV_NODISCARD result measure(const_document_node node, const format *dest,
                                     const opentlv_document_workspace_t *workspace,
                                     std::size_t &size) const noexcept
    {
        return call(opentlv_document_measure_format, node.node_, dest ? &dest->native() : nullptr,
                    workspace, &size);
    }

    OPENTLV_NODISCARD result encode(const_document_node node, const format *dest,
                                    mutable_byte_view output,
                                    const opentlv_document_workspace_t *workspace,
                                    std::size_t &written) const noexcept
    {
        return call(opentlv_document_encode_format, node.node_, dest ? &dest->native() : nullptr,
                    workspace, output.data, output.size, &written);
    }

private:
    static const opentlv_document_node_t **output_node(document_node *out) noexcept
    {
        return out ? &out->node_ : nullptr;
    }

    struct deleter {
        void operator()(opentlv_document_t *tree) const noexcept { opentlv_document_destroy(tree); }
    };

    // The facade reports a disengaged owner as invalid_arg. For a live tree the C
    // operation validates its arguments and controls all output updates.
    template<typename Operation, typename... Args>
    result call(Operation operation, Args... args) const noexcept
    {
        return tree_ ? from_c(operation(tree_.get(), args...)) : result::invalid_arg;
    }

    std::unique_ptr<opentlv_document_t, deleter> tree_;
};

} // namespace opentlv

#endif /* OPENTLV_DOCUMENT_DOCUMENT_HPP */
