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
typedef enum opentlv_kind {
    OPENTLV_KIND_PRIMITIVE = 0,  /**< The value is an opaque payload. */
    OPENTLV_KIND_CONSTRUCTED = 1 /**< The value holds zero or more complete child elements. */
} opentlv_kind_t;

/**
 * Caller policy for one tag. Store the kind and return OPENTLV_OK, or return an
 * error to reject the tag. The tag bytes are readable only during the call.
 * Return the same kind for the same tag bytes for as long as a cursor uses
 * the classifier, and do not call that cursor from the callback.
 */
typedef opentlv_result_t (*opentlv_classifier_classify_fn_t)(void *context,
                                                             const opentlv_tag_t *tag,
                                                             opentlv_kind_t *kind);

/** Explicit constructed-tag classification. Fixed TLV tags carry no such bit. */
typedef struct opentlv_classifier {
    opentlv_classifier_classify_fn_t classify; /**< Required callback. */
    void *context;                             /**< Passed unchanged to classify. May be null. */
} opentlv_classifier_t;

/** Position of an event in a depth-first, wire-order traversal. */
typedef enum opentlv_event_kind {
    OPENTLV_EVENT_KIND_BEGIN = 1,   /**< A constructed element opens. Its children follow. */
    OPENTLV_EVENT_KIND_ELEMENT = 2, /**< A complete primitive element. */
    OPENTLV_EVENT_KIND_END = 3      /**< The innermost open constructed element closes. */
} opentlv_event_kind_t;

/**
 * One structural event. The reader publishes every member. The writer reads
 * kind for every event and the element for BEGIN tags and ELEMENT events.
 * An END repeats its BEGIN tag, depth and offset and supplies the completed value.
 */
typedef struct opentlv_event {
    opentlv_event_kind_t kind; /**< BEGIN, ELEMENT or END. Zero is not an event. */
    size_t depth;              /**< Constructed elements enclosing this one. Roots have depth 0. */
    size_t offset;             /**< First tag byte, relative to the start of the reader's input. */
    opentlv_element_t
        element; /**< Borrowed tag and value. A streaming BEGIN can have an incomplete value. */
} opentlv_event_t;

/**
 * One open constructed element in a caller-owned traversal workspace. The
 * cursor using the workspace maintains the members. Do not read or
 * modify them while that cursor uses the workspace.
 */
typedef struct opentlv_frame {
    size_t start; /**< Offset of the open element's first tag byte. */
    size_t end;   /**< Reader: offset just past the element's value. Unused by the writer. */
} opentlv_frame_t;

/** One saved BEGIN and its absolute child limit and resume position. */
typedef struct opentlv_read_frame {
    opentlv_element_t element;
    size_t start;
    size_t value_end;
    size_t end;
    size_t hard_end;   /**< Nearest definite ancestor end. */
    size_t budget_end; /**< Earliest enclosing indefinite content limit. */
    size_t value_begin;
    int indefinite;
} opentlv_read_frame_t;

/** An open output reservation. limit includes the enclosing value budget. */
typedef struct opentlv_write_frame {
    size_t start;
    size_t value_begin;
    size_t limit;
    size_t end;
    int measured;
    size_t trailer;               /**< Bytes to emit when this container closes. */
    size_t reserved;              /**< Total outstanding trailers through this container. */
    opentlv_result_t limit_error; /**< Reason a child cannot cross limit. */
} opentlv_write_frame_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Classify a tag with the caller's policy and check the reported kind.
 *
 * classifier, its callback, tag and kind are required. tag->data may be null
 * only when tag->size is zero. Pass the callback's result through unchanged,
 * except that OPENTLV_END becomes OPENTLV_ERR_INVALID_ARG. A callback that returns
 * OPENTLV_OK without storing OPENTLV_KIND_PRIMITIVE or OPENTLV_KIND_CONSTRUCTED also
 * yields OPENTLV_ERR_INVALID_ARG. Flat reads and writes never classify tags.
 * @pre Store *kind separately from the classifier, the tag and its bytes.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG, or the callback's
 * error. On failure *kind is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_classifier_classify(
    const opentlv_classifier_t *classifier, const opentlv_tag_t *tag, opentlv_kind_t *kind);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_STRUCTURE_H */
