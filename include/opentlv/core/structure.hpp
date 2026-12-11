// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_STRUCTURE_HPP
#define OPENTLV_CORE_STRUCTURE_HPP

#include "opentlv/core/attributes.h"
#include "opentlv/core/element.hpp"
#include "opentlv/core/result.hpp"
#include "opentlv/core/structure.h"
#include "opentlv/core/tag.hpp"
#include <cstddef>
#include <functional>
#include <memory>
#include <type_traits>

namespace opentlv {

/** Structural role that a classifier assigns to a tag. */
enum class kind { primitive = OPENTLV_KIND_PRIMITIVE, constructed = OPENTLV_KIND_CONSTRUCTED };

OPENTLV_NODISCARD constexpr opentlv_kind_t to_c(kind role) noexcept
{
    return static_cast<opentlv_kind_t>(role);
}

OPENTLV_NODISCARD constexpr kind from_c(opentlv_kind_t role) noexcept
{
    return static_cast<kind>(role);
}

/** Position of an event in a depth-first, wire-order traversal. */
enum class event_kind {
    begin = OPENTLV_EVENT_KIND_BEGIN,
    element = OPENTLV_EVENT_KIND_ELEMENT,
    end = OPENTLV_EVENT_KIND_END
};

OPENTLV_NODISCARD constexpr opentlv_event_kind_t to_c(event_kind position) noexcept
{
    return static_cast<opentlv_event_kind_t>(position);
}

OPENTLV_NODISCARD constexpr event_kind from_c(opentlv_event_kind_t position) noexcept
{
    return static_cast<event_kind>(position);
}

/** One structural event. The element borrows the reader's input or the
 * writer's source bytes. The default kind is zero, which is not an event.
 */
struct event {
    event_kind kind{};
    std::size_t depth = 0;
    std::size_t offset = 0;
    element_view element{};
};

/** One open constructed element. The active cursor maintains the caller's frame. */
using frame = opentlv_frame_t;

/** Caller-owned frames for a Tree Reader or Tree Writer. The size is the depth limit. */
struct frame_workspace {
    frame *data = nullptr;
    std::size_t size = 0;
};

namespace detail {
class structure_access;
} // namespace detail

/** A tag policy for structural cursors. A default classifier has no policy,
 * and cursors reject it with null_arg. Copies refer to the same policy.
 */
class classifier {
    template<typename T>
    static constexpr bool is_classifier = std::is_same_v<std::remove_cv_t<T>, classifier>;

public:
    constexpr classifier() noexcept = default;

    /** Refer to an object called as policy(tag_view, kind &) with a
     * result and without throwing. Set the kind and return ok, or
     * return an error to reject the tag. Keep the policy alive and at the same
     * address while a cursor uses this classifier, and return the same kind
     * for the same tag bytes during that time.
     */
    template<typename Policy, typename = std::enable_if_t<!is_classifier<Policy>>>
    explicit classifier(Policy &policy) noexcept;

    /** A temporary policy would not outlive the cursors that use it. */
    template<typename Policy, typename = std::enable_if_t<!is_classifier<Policy>>>
    classifier(const Policy &&) = delete;

private:
    friend class detail::structure_access;

    constexpr explicit classifier(const opentlv_classifier_t &native) noexcept : native_(native) {}

    opentlv_classifier_t native_{};
};

namespace detail {

// Adapt structural events and policy callbacks at the C boundary.
class structure_access {
public:
    OPENTLV_NODISCARD static constexpr opentlv_event_t to_c(const event &item) noexcept
    {
        return {opentlv::to_c(item.kind), item.depth, item.offset, opentlv::to_c(item.element)};
    }

    OPENTLV_NODISCARD static constexpr event from_c(const opentlv_event_t &item) noexcept
    {
        return {opentlv::from_c(item.kind), item.depth, item.offset, opentlv::from_c(item.element)};
    }

    OPENTLV_NODISCARD static constexpr opentlv_classifier_t to_c(const classifier &policy) noexcept
    {
        return policy.native_;
    }

    OPENTLV_NODISCARD static constexpr classifier
    from_c(const opentlv_classifier_t &policy) noexcept
    {
        return classifier{policy};
    }

    template<typename Policy>
    OPENTLV_NODISCARD static opentlv_classifier_t bind(Policy &policy) noexcept
    {
        static_assert(std::is_object_v<Policy>, "Pass a callable object, not a function");
        static_assert(std::is_nothrow_invocable_r_v<result, Policy &, tag_view, kind &>,
                      "The policy must accept (tag_view, kind &) noexcept and return result");
        return {&classify<Policy>,
                const_cast<void *>(static_cast<const void *>(std::addressof(policy)))};
    }

private:
    // Store only a valid kind. opentlv_classifier_classify initializes *out to a value that is
    // not a kind, so a policy that returns ok without setting one is rejected.
    // C++ must not read that value through the C enum type.
    template<typename Policy>
    OPENTLV_NODISCARD static opentlv_result_t classify(void *context, const opentlv_tag_t *tag,
                                                       opentlv_kind_t *out) noexcept
    {
        auto role = static_cast<kind>(-1);
        const result code =
            std::invoke(*static_cast<Policy *>(context), opentlv::from_c(*tag), role);
        if (code == result::ok && (role == kind::primitive || role == kind::constructed)) {
            *out = opentlv::to_c(role);
        }
        return opentlv::to_c(code);
    }
};

} // namespace detail

template<typename Policy, typename>
inline classifier::classifier(Policy &policy) noexcept
    : native_(detail::structure_access::bind(policy))
{
}

OPENTLV_NODISCARD constexpr opentlv_event_t to_c(const event &item) noexcept
{
    return detail::structure_access::to_c(item);
}

OPENTLV_NODISCARD constexpr event from_c(const opentlv_event_t &item) noexcept
{
    return detail::structure_access::from_c(item);
}

/** The native classifier refers to the same callback and context. */
OPENTLV_NODISCARD constexpr opentlv_classifier_t to_c(const classifier &policy) noexcept
{
    return detail::structure_access::to_c(policy);
}

/** Wrap a C callback and context, for example one shared with C code. */
OPENTLV_NODISCARD constexpr classifier from_c(const opentlv_classifier_t &policy) noexcept
{
    return detail::structure_access::from_c(policy);
}

/** Classify a tag through opentlv_classifier_classify(). Failure preserves kind. */
OPENTLV_NODISCARD inline result classify(const classifier &policy, tag_view tag,
                                         kind &role) noexcept
{
    const auto native = to_c(policy);
    const auto source = to_c(tag);
    opentlv_kind_t out;
    const auto code = opentlv_classifier_classify(&native, &source, &out);
    if (code == OPENTLV_OK) {
        role = from_c(out);
    }
    return from_c(code);
}

} // namespace opentlv

#endif /* OPENTLV_CORE_STRUCTURE_HPP */
