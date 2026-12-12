// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_DOCUMENT_HPP
#define OPENTLV_DOCUMENT_DOCUMENT_HPP

#include "opentlv/core/bytes.hpp"
#include "opentlv/core/structure.hpp"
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

    /** First direct child, or first root for a null parent. */
    OPENTLV_NODISCARD result first_child(document_node parent, document_node &out) noexcept
    {
        return read(opentlv_document_first_child, parent.node_, &out.node_);
    }

    OPENTLV_NODISCARD result first_child(const_document_node parent,
                                         const_document_node &out) const noexcept
    {
        return read(opentlv_document_first_child, parent.node_, &out.node_);
    }

    /** Last direct child, or last root for a null parent. */
    OPENTLV_NODISCARD result last_child(document_node parent, document_node &out) noexcept
    {
        return read(opentlv_document_last_child, parent.node_, &out.node_);
    }

    OPENTLV_NODISCARD result last_child(const_document_node parent,
                                        const_document_node &out) const noexcept
    {
        return read(opentlv_document_last_child, parent.node_, &out.node_);
    }

    /** Next sibling, or null at the end of the sequence. */
    OPENTLV_NODISCARD result next_sibling(document_node node, document_node &out) noexcept
    {
        return read(opentlv_document_next_sibling, node.node_, &out.node_);
    }

    OPENTLV_NODISCARD result next_sibling(const_document_node node,
                                          const_document_node &out) const noexcept
    {
        return read(opentlv_document_next_sibling, node.node_, &out.node_);
    }

    /** Previous sibling, or null at the beginning of the sequence. */
    OPENTLV_NODISCARD result prev_sibling(document_node node, document_node &out) noexcept
    {
        return read(opentlv_document_prev_sibling, node.node_, &out.node_);
    }

    OPENTLV_NODISCARD result prev_sibling(const_document_node node,
                                          const_document_node &out) const noexcept
    {
        return read(opentlv_document_prev_sibling, node.node_, &out.node_);
    }

    /** Containing node, or null for a root. */
    OPENTLV_NODISCARD result parent(document_node node, document_node &out) noexcept
    {
        return read(opentlv_document_parent, node.node_, &out.node_);
    }

    OPENTLV_NODISCARD result parent(const_document_node node,
                                    const_document_node &out) const noexcept
    {
        return read(opentlv_document_parent, node.node_, &out.node_);
    }

    /** Find the next matching direct child. Null after starts at the first child. */
    OPENTLV_NODISCARD result find_child(document_node parent, document_node after, tag_view tag,
                                        document_node &out) noexcept
    {
        const auto native = to_c(tag);
        return read(opentlv_document_find_child, parent.node_, after.node_, &native, &out.node_);
    }

    OPENTLV_NODISCARD result find_child(const_document_node parent, const_document_node after,
                                        tag_view tag, const_document_node &out) const noexcept
    {
        const auto native = to_c(tag);
        return read(opentlv_document_find_child, parent.node_, after.node_, &native, &out.node_);
    }

    OPENTLV_NODISCARD result revision(std::uint64_t &out) const noexcept
    {
        return read(opentlv_document_revision, &out);
    }

    OPENTLV_NODISCARD result kind(const_document_node node, opentlv::kind &out) const noexcept
    {
        opentlv_kind_t native;
        const auto status = read(opentlv_document_kind, node.node_, &native);
        if (status == result::ok) {
            out = from_c(native);
        }
        return status;
    }

    /** Borrow the node's tag and primitive payload until the node is invalidated. */
    OPENTLV_NODISCARD result element(const_document_node node, element_view &out) const noexcept
    {
        opentlv_element_t native;
        const auto status = read(opentlv_document_element, node.node_, &native);
        if (status == result::ok) {
            out = from_c(native);
        }
        return status;
    }

    OPENTLV_NODISCARD result source_location(const_document_node node,
                                             opentlv_document_source_location_t &out) const noexcept
    {
        return read(opentlv_document_source_location, node.node_, &out);
    }

private:
    struct deleter {
        void operator()(opentlv_document_t *tree) const noexcept { opentlv_document_destroy(tree); }
    };

    // The facade reports a disengaged owner as invalid_arg. For a live tree the C
    // operation validates its arguments and writes its outputs only on success.
    template<typename Operation, typename... Args>
    result read(Operation operation, Args... args) const noexcept
    {
        return tree_ ? from_c(operation(tree_.get(), args...)) : result::invalid_arg;
    }

    std::unique_ptr<opentlv_document_t, deleter> tree_;
};

} // namespace opentlv

#endif /* OPENTLV_DOCUMENT_DOCUMENT_HPP */
