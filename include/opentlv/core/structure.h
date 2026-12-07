// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_STRUCTURE_H
#define OPENTLV_CORE_STRUCTURE_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/element.h"
#include "opentlv/core/export.h"
#include "opentlv/core/result.h"
#include <stddef.h>

/** @file
 * @brief Tag classification, structural events and traversal frames shared by
 * the nested Fixed TLV reader and writer.
 * @ingroup core
 */

/** Structural role that the caller's classifier assigns to a tag. */
typedef enum tlv_kind {
    TLV_KIND_PRIMITIVE = 0,  /**< The value is an opaque payload. */
    TLV_KIND_CONSTRUCTED = 1 /**< The value holds zero or more complete child elements. */
} tlv_kind_t;

/**
 * Caller policy for one tag. Store the kind and return TLV_OK, or return an
 * error to reject the tag. The tag bytes are readable only during the call.
 * Return the same kind for the same tag bytes for as long as a cursor uses
 * the classifier, and do not call that cursor from the callback.
 */
typedef tlv_result_t (*tlv_classify_fn_t)(void *context, const tlv_tag_t *tag, tlv_kind_t *kind);

/** Explicit constructed-tag classification. Fixed TLV tags carry no such bit. */
typedef struct tlv_classifier {
    tlv_classify_fn_t classify; /**< Required callback. */
    void *context;              /**< Passed unchanged to classify. May be null. */
} tlv_classifier_t;

/** Position of an event in a depth-first, wire-order traversal. */
typedef enum tlv_event_kind {
    TLV_EVENT_BEGIN = 1,   /**< A constructed element opens. Its children follow. */
    TLV_EVENT_ELEMENT = 2, /**< A complete primitive element. */
    TLV_EVENT_END = 3      /**< The innermost open constructed element closes. */
} tlv_event_kind_t;

/**
 * One structural event. The reader publishes every member. The writer reads
 * kind for every event and the element for BEGIN tags and ELEMENT events.
 * An END repeats the depth, offset and element of its BEGIN.
 */
typedef struct tlv_event {
    tlv_event_kind_t kind; /**< BEGIN, ELEMENT or END. Zero is not an event. */
    size_t depth;          /**< Constructed elements enclosing this one. Roots have depth 0. */
    size_t offset;         /**< First tag byte, relative to the start of the reader's input. */
    tlv_element_t element; /**< Borrowed tag and value. A BEGIN value spans all child bytes. */
} tlv_event_t;

/**
 * One open constructed element in a caller-owned traversal workspace. The
 * cursor that owns the workspace maintains the members. Do not read or
 * modify them while that cursor uses the workspace.
 */
typedef struct tlv_frame {
    size_t start; /**< Offset of the open element's first tag byte. */
    size_t end;   /**< Reader: offset just past the element's value. Unused by the writer. */
} tlv_frame_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Classify a tag with the caller's policy and check the reported kind.
 *
 * classifier, its callback, tag and kind are required. tag->data may be null
 * only when tag->size is zero. Pass the callback's result through unchanged,
 * except that TLV_END becomes TLV_ERR_INVALID_ARG. A callback that returns
 * TLV_OK without storing TLV_KIND_PRIMITIVE or TLV_KIND_CONSTRUCTED also
 * yields TLV_ERR_INVALID_ARG. Flat reads and writes never classify tags.
 * @pre Store *kind separately from the classifier, the tag and its bytes.
 * @return TLV_OK, TLV_ERR_NULL_ARG, TLV_ERR_INVALID_ARG, or the callback's
 * error. On failure *kind is unchanged.
 */
TLV_NODISCARD OPENTLV_CORE_API tlv_result_t tlv_classify(const tlv_classifier_t *classifier,
                                                         const tlv_tag_t *tag, tlv_kind_t *kind);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_STRUCTURE_H */
