// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/import.h"
#include "opentlv/io/reader/tree_reader.h"
#include "internal/storage.h"

/*
 * Parsing and the builder append each BEGIN or ELEMENT to the innermost open
 * node as an insertion at its end would, without changing the revision. The
 * Tree Reader frames and classifies parsed elements, so parsing reuses its
 * kind. The builder validates and classifies each event itself. Neither
 * keeps a frame stack: an END climbs to the parent of the open node.
 */

/*
 * The element and kind of a BEGIN or ELEMENT. A BEGIN's value is a reader
 * output that the node does not copy, so its element has an empty value.
 */
static tlv_kind_t event_element(const tlv_event_t *event, tlv_element_t *element)
{
    *element = event->element;
    if (event->kind != TLV_EVENT_BEGIN) {
        return TLV_KIND_PRIMITIVE;
    }
    element->value.data = NULL;
    element->value.size = 0;
    return TLV_KIND_CONSTRUCTED;
}

/* Close the innermost open node, if there is one. */
static tlv_result_t close_node(tlv_node_t **open)
{
    if (!*open) {
        return TLV_ERR_INVALID_ARG;
    }
    *open = (*open)->parent;
    return TLV_OK;
}

/*
 * Check the limits for element under *open, allocate its node and append
 * it. A constructed node becomes the innermost open node. added is the
 * element's encoded size. On failure nothing changes.
 */
static tlv_result_t append(tlv_document_t *document, tlv_node_t **open,
                           const tlv_element_t *element, tlv_kind_t kind, size_t added)
{
    tlv_result_t result = check_limits(document, *open, kind, added, 0, document->nodes);
    if (result != TLV_OK) {
        return result;
    }
    tlv_node_t *node;
    result = node_create(document, element, kind, &node);
    if (result != TLV_OK) {
        return result;
    }
    node_append(document, *open, node);
    if (kind == TLV_KIND_CONSTRUCTED) {
        *open = node;
    }
    return TLV_OK;
}

tlv_result_t tlv_document_parse(const tlv_document_options_t *options, const uint8_t *data,
                                size_t size, tlv_frame_t *frames, size_t capacity,
                                tlv_document_t **document)
{
    if (!options || !document || (!data && size != 0) || (!frames && capacity != 0)) {
        return TLV_ERR_NULL_ARG;
    }
    tlv_document_t *created;
    tlv_result_t result = tlv_document_create(options, &created);
    if (result != TLV_OK) {
        return result;
    }
    /* The document has validated every argument that initialization checks. */
    tlv_tree_reader_t reader;
    result = tlv_tree_reader_init(&reader, data, size, &created->format, &created->classifier,
                                  frames, capacity);
    tlv_node_t *open = NULL;
    tlv_event_t event;
    while (result == TLV_OK && (result = tlv_tree_reader_next(&reader, &event)) == TLV_OK) {
        if (event.kind == TLV_EVENT_END) {
            /* The reader closes only elements that it opened, so this succeeds. */
            result = close_node(&open);
        } else {
            tlv_element_t element;
            const tlv_kind_t kind = event_element(&event, &element);
            /* The element lies within the input, so its encoding fits size_t. */
            const size_t added = created->header_size + (size_t)element.value.size;
            result = append(created, &open, &element, kind, added);
        }
    }
    if (result != TLV_END) {
        tlv_document_destroy(created);
        return result;
    }
    *document = created;
    return TLV_OK;
}

tlv_result_t tlv_document_builder_create(const tlv_document_options_t *options,
                                         tlv_document_builder_t **builder)
{
    if (!builder) {
        return TLV_ERR_NULL_ARG;
    }
    tlv_document_t *document;
    const tlv_result_t result = tlv_document_create(options, &document);
    if (result != TLV_OK) {
        return result;
    }
    tlv_document_builder_t *created =
        (tlv_document_builder_t *)document_allocate(document, sizeof *created);
    if (!created) {
        tlv_document_destroy(document);
        return TLV_ERR_ALLOCATION;
    }
    created->document = document;
    created->open = NULL;
    created->allocator = document->allocator;
    *builder = created;
    return TLV_OK;
}

void tlv_document_builder_destroy(tlv_document_builder_t *builder)
{
    if (!builder) {
        return;
    }
    /* Releasing the builder ends its record, so copy the allocator first. */
    const tlv_allocator_t allocator = builder->allocator;
    tlv_document_destroy(builder->document);
    allocator.release(allocator.context, builder, sizeof *builder);
}

tlv_result_t tlv_document_builder_add(tlv_document_builder_t *builder, const tlv_event_t *event)
{
    if (!builder || !event) {
        return TLV_ERR_NULL_ARG;
    }
    tlv_document_t *document = builder->document;
    if (!document) {
        return TLV_ERR_INVALID_ARG;
    }
    if (event->kind == TLV_EVENT_END) {
        return close_node(&builder->open);
    }
    if (event->kind != TLV_EVENT_BEGIN && event->kind != TLV_EVENT_ELEMENT) {
        return TLV_ERR_INVALID_ARG;
    }
    tlv_element_t element;
    const tlv_kind_t expected = event_element(event, &element);
    size_t added;
    tlv_result_t result = tlv_fixed_element_size(&document->format, &element, &added);
    if (result != TLV_OK) {
        return result;
    }
    tlv_kind_t kind;
    result = tlv_classify(&document->classifier, &element.tag, &kind);
    if (result != TLV_OK) {
        return result;
    }
    /* A BEGIN needs a constructed tag, and an ELEMENT a primitive one. */
    if (kind != expected) {
        return TLV_ERR_INVALID_ARG;
    }
    return append(document, &builder->open, &element, kind, added);
}

tlv_result_t tlv_document_builder_finish(tlv_document_builder_t *builder, tlv_document_t **document)
{
    if (!builder || !document) {
        return TLV_ERR_NULL_ARG;
    }
    if (!builder->document || builder->open) {
        return TLV_ERR_INVALID_ARG;
    }
    *document = builder->document;
    builder->document = NULL;
    return TLV_OK;
}
