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
 *
 * Every import computes each node's source location from the event's offset
 * and declared value size. Only a document that records locations stores
 * it. Reader events lie within their input, so only the builder, whose
 * events come from the caller, checks the location's arithmetic.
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
 * Check the limits in tree, allocate a node owned by document and append it.
 * For an edit, tree holds only the detached subtree. A constructed node
 * becomes the innermost open node. added is the node's initial encoded size.
 */
static tlv_result_t append(tlv_document_t *document, tlv_document_t *tree, tlv_node_t **open,
                           const tlv_element_t *element, tlv_kind_t kind, size_t added,
                           const tlv_source_location_t *location)
{
    tlv_result_t result = check_limits(tree, *open, kind, added, 0, tree->nodes);
    if (result != TLV_OK) {
        return result;
    }
    tlv_node_t *node;
    result = node_create(document, element, kind, location, &node);
    if (result != TLV_OK) {
        return result;
    }
    node_append(tree, *open, node, 1);
    if (kind == TLV_KIND_CONSTRUCTED) {
        *open = node;
    }
    return TLV_OK;
}

/*
 * Append the reader's remaining events. Their locations are offset by base,
 * the position of the reader's input within the input of the import. The
 * reader's input ends within that input, so no location sum wraps.
 */
static tlv_result_t read_events(tlv_document_t *document, tlv_document_t *tree,
                                tlv_tree_reader_t *reader, tlv_node_t **open, size_t base,
                                tlv_result_t result)
{
    tlv_event_t event;
    while (result == TLV_OK && (result = tlv_tree_reader_next(reader, &event)) == TLV_OK) {
        if (event.kind == TLV_EVENT_END) {
            result = close_node(open);
        } else {
            tlv_element_t element;
            const tlv_kind_t kind = event_element(&event, &element);
            /* The element lies within the input, so its encoding fits size_t.
             * A BEGIN adds only its header until its children arrive. */
            const tlv_source_location_t location = {
                base + event.offset, tree->header_size + (size_t)event.element.value.size};
            const size_t added = tree->header_size + (size_t)element.value.size;
            result = append(document, tree, open, &element, kind, added, &location);
        }
    }
    return result == TLV_END ? TLV_OK : result;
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
    result = read_events(created, created, &reader, &open, 0, result);
    if (result != TLV_OK) {
        tlv_document_destroy(created);
        return result;
    }
    *document = created;
    return TLV_OK;
}

/* Count only the nodes that a replacement will remove. */
static size_t subtree_nodes(const tlv_node_t *root)
{
    size_t nodes = 1;
    const tlv_node_t *node = root;
    for (;;) {
        if (node->first_child) {
            node = node->first_child;
        } else {
            while (node != root && !node->next) {
                node = node->parent;
            }
            if (node == root) {
                return nodes;
            }
            node = node->next;
        }
        ++nodes;
    }
}

/*
 * The root's full extent is known. reader will supply only its remaining
 * events, from a constructed value or from the rest of a selected element.
 * The root lies at offset 0 of the import's input, and the reader's input
 * starts at base within it.
 */
static tlv_result_t import_subtree(tlv_document_t *document, tlv_node_t *parent, tlv_node_t *before,
                                   tlv_node_t *target, tlv_tree_reader_t *reader, size_t base,
                                   const tlv_element_t *root, tlv_kind_t kind,
                                   const tlv_node_t **output)
{
    const size_t removed = target ? node_encoded_size(document, target) : 0;
    const size_t retained = document->nodes - (target ? subtree_nodes(target) : 0);
    const size_t added = document->header_size + (size_t)root->value.size;
    tlv_result_t result = check_limits(document, parent, kind, added, removed, retained);
    if (result != TLV_OK) {
        return result;
    }

    /*
     * The node budget includes the new root and every descendant. A
     * constructed node adds only its header when opened. Its children add
     * the bytes of its value, so the staged size grows to the full extent
     * already checked against the destination's size limit.
     */
    tlv_document_t staged = *document;
    staged.first = NULL;
    staged.last = NULL;
    staged.nodes = 0;
    staged.size = 0;
    staged.max_size = added;
    staged.max_nodes -= retained;
    for (const tlv_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        --staged.max_depth;
    }

    tlv_node_t *open = NULL;
    const size_t initial = kind == TLV_KIND_CONSTRUCTED ? staged.header_size : added;
    const tlv_source_location_t location = {0, added};
    result = append(document, &staged, &open, root, kind, initial, &location);
    if (result != TLV_OK) {
        return result;
    }
    result = read_events(document, &staged, reader, &open, base, TLV_OK);
    if (result != TLV_OK) {
        release_subtree(document, staged.first);
        return result;
    }

    if (target) {
        node_replace(document, target, staged.first, staged.nodes);
    } else {
        node_link(document, parent, before, staged.first, staged.nodes);
    }
    ++document->revision;
    if (output) {
        *output = staged.first;
    }
    return TLV_OK;
}

static tlv_result_t import_constructed(tlv_document_t *document, tlv_node_t *parent,
                                       tlv_node_t *before, tlv_node_t *target,
                                       const tlv_element_t *element, tlv_frame_t *frames,
                                       size_t capacity, const tlv_node_t **output)
{
    size_t encoded;
    tlv_result_t result = tlv_fixed_element_size(&document->format, element, &encoded);
    if (result != TLV_OK) {
        return result;
    }
    tlv_tree_reader_t reader;
    result = tlv_tree_reader_init(&reader, element->value.data, encoded - document->header_size,
                                  &document->format, &document->classifier, frames, capacity);
    if (result != TLV_OK) {
        return result;
    }
    tlv_kind_t kind;
    result = tlv_classify(&document->classifier, &element->tag, &kind);
    if (result != TLV_OK) {
        return result;
    }
    if (kind != TLV_KIND_CONSTRUCTED) {
        return TLV_ERR_INVALID_ARG;
    }
    /* The reader's input is the value, which follows the root's header. */
    return import_subtree(document, parent, before, target, &reader, document->header_size, element,
                          kind, output);
}

tlv_result_t tlv_document_insert_constructed(tlv_document_t *document, const tlv_node_t *parent,
                                             const tlv_node_t *before, const tlv_element_t *element,
                                             tlv_frame_t *frames, size_t capacity,
                                             const tlv_node_t **node)
{
    if (!document || !element) {
        return TLV_ERR_NULL_ARG;
    }
    if (invalid_position(document, parent, before)) {
        return TLV_ERR_INVALID_ARG;
    }
    return import_constructed(document, (tlv_node_t *)parent, (tlv_node_t *)before, NULL, element,
                              frames, capacity, node);
}

tlv_result_t tlv_document_replace_constructed(tlv_document_t *document, const tlv_node_t *node,
                                              const tlv_element_t *element, tlv_frame_t *frames,
                                              size_t capacity, const tlv_node_t **replacement)
{
    if (!document || !node || !element) {
        return TLV_ERR_NULL_ARG;
    }
    if (node_foreign(document, node)) {
        return TLV_ERR_INVALID_ARG;
    }
    return import_constructed(document, node->parent, NULL, (tlv_node_t *)node, element, frames,
                              capacity, replacement);
}

tlv_result_t tlv_document_insert_subtree(tlv_document_t *document, const tlv_node_t *parent,
                                         const tlv_node_t *before, const uint8_t *data, size_t size,
                                         tlv_frame_t *frames, size_t capacity,
                                         const tlv_node_t **node)
{
    if (!document) {
        return TLV_ERR_NULL_ARG;
    }
    tlv_tree_reader_t reader;
    tlv_result_t result = tlv_tree_reader_init(&reader, data, size, &document->format,
                                               &document->classifier, frames, capacity);
    if (result != TLV_OK) {
        return result;
    }
    if (invalid_position(document, parent, before)) {
        return TLV_ERR_INVALID_ARG;
    }
    tlv_event_t root;
    result = tlv_tree_reader_next(&reader, &root);
    if (result != TLV_OK) {
        return result == TLV_END ? TLV_ERR_INVALID_ARG : result;
    }
    if (root.element.value.size != size - document->header_size) {
        return TLV_ERR_INVALID_ARG;
    }
    const tlv_kind_t kind =
        root.kind == TLV_EVENT_BEGIN ? TLV_KIND_CONSTRUCTED : TLV_KIND_PRIMITIVE;
    return import_subtree(document, (tlv_node_t *)parent, (tlv_node_t *)before, NULL, &reader, 0,
                          &root.element, kind, node);
}

/*
 * The location of a caller's BEGIN or ELEMENT: its offset, over the header
 * and the declared value size. The element has passed
 * tlv_fixed_element_size, so an ELEMENT's encoding fits size_t, but a
 * BEGIN's declared value size has not been checked.
 */
static tlv_result_t event_location(const tlv_document_t *document, const tlv_event_t *event,
                                   tlv_source_location_t *location)
{
    const tlv_size_t declared = event->element.value.size;
    if (declared > SIZE_MAX - document->header_size) {
        return TLV_ERR_OVERFLOW;
    }
    const size_t size = document->header_size + (size_t)declared;
    if (event->offset > SIZE_MAX - size) {
        return TLV_ERR_OVERFLOW;
    }
    location->offset = event->offset;
    location->size = size;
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
    tlv_source_location_t location = {0, 0};
    if (document->location_size != 0) {
        result = event_location(document, event, &location);
        if (result != TLV_OK) {
            return result;
        }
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
    return append(document, document, &builder->open, &element, kind, added, &location);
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

tlv_result_t tlv_document_source_location(const tlv_document_t *document, const tlv_node_t *node,
                                          tlv_source_location_t *location)
{
    if (!document || !node || !location) {
        return TLV_ERR_NULL_ARG;
    }
    if (node_foreign(document, node)) {
        return TLV_ERR_INVALID_ARG;
    }
    *location = node_location(document, node);
    return TLV_OK;
}
