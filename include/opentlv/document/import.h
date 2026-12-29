// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_DOCUMENT_IMPORT_H
#define OPENTLV_DOCUMENT_IMPORT_H

#include "opentlv/core/attributes.h"
#include "opentlv/core/result.h"
#include "opentlv/core/structure.h"
#include "opentlv/document/document.h"
#include "opentlv/document/export.h"
#include <stddef.h>
#include <stdint.h>

/** @file
 * @brief Build or edit an owned document from complete framed input or
 * build one from structural events.
 * @ingroup document
 */

/** An unfinished document and the open node that the next event extends.
 * Create with opentlv_document_builder_create() and release with
 * opentlv_document_builder_destroy(). The layout is private.
 */
typedef struct opentlv_document_builder opentlv_document_builder_t;

/**
 * The bytes that an imported node's element occupied in the input of the
 * call that imported it. A zero size means that the node has no location.
 */
typedef struct {
    size_t offset; /**< First framing byte, relative to the start of that input. */
    size_t size;   /**< Complete original extent including trailing framing. */
} opentlv_document_source_location_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Read complete Fixed TLV input into a new document.
 *
 * The input holds zero or more complete roots in options->format. A Tree
 * Reader frames and classifies each element with the options' classifier and
 * the caller's workspace of capacity frames. Each element becomes a node, in
 * wire order. The document copies every tag and primitive payload, so the
 * input and the workspace need only last for the call. Source locations,
 * when recorded, are relative to data. data may be null when size is zero,
 * and frames may be null when capacity is zero.
 * @pre The workspace must not overlap the input.
 * @return OPENTLV_OK, a result of opentlv_document_create(), OPENTLV_ERR_TRUNCATED,
 * OPENTLV_ERR_NESTING, a classifier error, OPENTLV_ERR_INVALID_ARG for an invalid
 * classification, OPENTLV_ERR_DEPTH, OPENTLV_ERR_LIMIT or OPENTLV_ERR_ALLOCATION. On
 * failure *document is unchanged and the call has released every block it
 * allocated.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_parse(const opentlv_document_options_t *options, const uint8_t *data, size_t size,
                       opentlv_frame_t *frames, size_t capacity, opentlv_document_t **document);

/**
 * @brief Insert a constructed node and the children encoded in its value.
 *
 * A null parent selects the roots and a null before appends. The tag must
 * classify as constructed. The value holds zero or more complete Fixed TLV
 * elements in the document's format. The supplied frames are scratch space
 * for constructed descendants of the new node. The document's depth limit
 * also counts the new node and its ancestors. Source locations, when
 * recorded, are relative to the element's encoding: the new node lies at
 * offset 0 and its children follow its header. frames may be null when
 * capacity is zero. node may be null when the handle is not needed.
 * @pre The workspace must not overlap input or document storage. Input may
 * borrow the document's tag or primitive value bytes.
 * @return OPENTLV_OK, a result of opentlv_document_insert(), OPENTLV_ERR_TRUNCATED for
 * an incomplete direct child or OPENTLV_ERR_NESTING for a child that exceeds
 * a nested element's bounds. Success increments the revision once and
 * preserves existing handles and views. On failure the document, its
 * handles and views, and *node are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_insert_constructed(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const opentlv_element_t *element,
    opentlv_frame_t *frames, size_t capacity, const opentlv_document_node_t **node);

/**
 * @brief Replace node and its descendants with a constructed node and the
 * children encoded in its value.
 *
 * The replacement takes node's position. Input and workspace follow
 * opentlv_document_insert_constructed(). Limits are checked as if the entire
 * old subtree had been removed. The call copies all input it needs before
 * releasing that subtree, so element may borrow its bytes. replacement may
 * be null when the handle is not needed.
 * @return The results of opentlv_document_insert_constructed(). Success
 * increments the revision once and invalidates only the removed subtree's
 * handles and views. On failure the document, its handles and views, and
 * *replacement are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_replace_constructed(
    opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_element_t *element, opentlv_frame_t *frames, size_t capacity,
    const opentlv_document_node_t **replacement);

/**
 * @brief Insert one selected Fixed TLV element, including its descendants.
 *
 * A null parent selects the roots and a null before appends. The caller
 * supplies the exact encoded span of a primitive or constructed element.
 * The Tree Reader uses the document's format and classifier. The scratch
 * workspace counts constructed levels from the selected root, including
 * that root when constructed. The document's depth limit includes the
 * destination ancestors. Source locations, when recorded, are relative to
 * data, so the selected element lies at offset 0. frames may be null when
 * capacity is zero. node may be null when the handle is not needed.
 * @pre The workspace must not overlap input or document storage. Input may
 * borrow the document's tag or primitive value bytes.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG for an empty span,
 * trailing bytes, an invalid position or classification, OPENTLV_ERR_TRUNCATED,
 * OPENTLV_ERR_NESTING, a classifier error, OPENTLV_ERR_DEPTH, OPENTLV_ERR_INVALID_LENGTH,
 * OPENTLV_ERR_OVERFLOW, OPENTLV_ERR_LIMIT or OPENTLV_ERR_ALLOCATION. Success increments
 * the revision once and preserves existing handles and views. On failure
 * the document, its handles and views, and *node are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_insert_subtree(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const uint8_t *data, size_t size,
    opentlv_frame_t *frames, size_t capacity, const opentlv_document_node_t **node);

/**
 * @brief Validate and copy the options and create a builder that holds an
 * empty, unfinished document.
 *
 * Creation checks the options as opentlv_document_create() does and allocates
 * with the selected allocator. It does not call the classifier.
 * @return The results of opentlv_document_create(). On failure *builder is
 * unchanged and nothing remains allocated.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_builder_create(
    const opentlv_document_options_t *options, opentlv_document_builder_t **builder);

/**
 * @brief Release the builder and the document it has not published.
 *
 * A null builder is ignored. A document published by
 * opentlv_document_builder_finish() belongs to the caller and is not affected.
 * Destruction never calls the classifier, never fails and does not recurse.
 */
OPENTLV_DOCUMENT_API void opentlv_document_builder_destroy(opentlv_document_builder_t *builder);

/**
 * @brief Add one structural event to the unfinished document.
 *
 * A BEGIN appends an empty constructed node to the innermost open node, or
 * as a root, and opens it. An ELEMENT appends a primitive node there. An END
 * closes the innermost open node. Like a Tree Writer, the builder ignores
 * the depth, a BEGIN value and the element of an END. It ignores the offset
 * and a BEGIN's value size too, unless the document records source
 * locations: a BEGIN or ELEMENT then records offset as the node's location,
 * which spans the header and the value size. The event and its bytes need
 * only last for the call.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, OPENTLV_ERR_INVALID_ARG,
 * OPENTLV_ERR_INVALID_TAG_SIZE, OPENTLV_ERR_NATIVE_SIZE, OPENTLV_ERR_INVALID_LENGTH,
 * OPENTLV_ERR_OVERFLOW, also for a location that ends past SIZE_MAX, a
 * classifier error, OPENTLV_ERR_DEPTH, OPENTLV_ERR_LIMIT or
 * OPENTLV_ERR_ALLOCATION. On failure the builder and its unfinished document are
 * unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_builder_add(opentlv_document_builder_t *builder, const opentlv_event_t *event);

/**
 * @brief Publish the document once every opened node has been closed.
 *
 * On success *document receives the document, which the caller owns and
 * releases with opentlv_document_destroy(). The builder then holds no document.
 * Later adds and finishes return OPENTLV_ERR_INVALID_ARG, and the builder must
 * still be destroyed.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG, or OPENTLV_ERR_INVALID_ARG while a node is
 * open or after a successful finish. On failure the builder and *document
 * are unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t
opentlv_document_builder_finish(opentlv_document_builder_t *builder, opentlv_document_t **document);

/**
 * @brief Store where node's element lay in the input that imported it.
 *
 * A document created with OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS records the
 * location of each node that a parse, a builder event or a wire-backed edit
 * creates. Later edits never change a recorded location. A node inserted
 * from an element, and every node of a document without the flag, has no
 * location: the call stores a zero offset and size.
 * @return OPENTLV_OK, OPENTLV_ERR_NULL_ARG or OPENTLV_ERR_INVALID_ARG for a node of
 * another document. On failure *location is unchanged.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_source_location(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    opentlv_document_source_location_t *location);

/** Historical start and complete encoded extent. An absent observation has
 * present equal to zero and a zeroed location.
 */
typedef struct opentlv_document_source_span {
    int present;
    opentlv_document_source_location_t location;
} opentlv_document_source_span_t;

OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_source_span(
    const opentlv_document_t *document, const opentlv_document_node_t *node,
    opentlv_document_source_span_t *source);

/** Parse complete roots with a generic structural reader. Frames are exclusive
 * scratch for the call, one per open constructed node. The tree owns its bytes.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_parse_format(
    const opentlv_document_format_options_t *options, const uint8_t *data, size_t size,
    opentlv_read_frame_t *frames, size_t capacity, opentlv_document_t **document);

/** Import exactly one complete home-format element. Source offsets start at data. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_insert_subtree_format(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const uint8_t *data, size_t size,
    opentlv_read_frame_t *frames, size_t capacity, const opentlv_document_node_t **node);

/** Import an owned constructed tag and the children encoded in its value.
 * The semantic root has no source span. Child offsets start at value.data.
 * The supplied workspace covers constructed descendants only.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_insert_constructed_format(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const opentlv_element_t *element,
    opentlv_read_frame_t *frames, size_t capacity, const opentlv_document_node_t **node);

OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_replace_constructed_format(
    opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_element_t *element, opentlv_read_frame_t *frames, size_t capacity,
    const opentlv_document_node_t **replacement);

OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_builder_create_format(
    const opentlv_document_format_options_t *options, opentlv_document_builder_t **builder);

/** Submit an event with its original complete wire span, or null for a semantic
 * event. A supplied span must be nonempty and its exclusive end must fit size_t.
 * END only closes the open node. Failure preserves the builder for retry.
 */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_builder_add_source(
    opentlv_document_builder_t *builder, const opentlv_event_t *event,
    const opentlv_document_source_location_t *source);

/** Select the form on BEGIN. For an indefinite BEGIN, pass a null source;
 * supply its complete original span, including EOC, on END. Pass a null form
 * on ELEMENT and END. A null form on BEGIN selects definite. Omitting the span records no new location.
 * Fixed builders use the source supplied on BEGIN. */
OPENTLV_NODISCARD OPENTLV_DOCUMENT_API opentlv_result_t opentlv_document_builder_add_form(
    opentlv_document_builder_t *builder, const opentlv_event_t *event, const opentlv_form_t *form,
    const opentlv_document_source_location_t *source);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_DOCUMENT_IMPORT_H */
