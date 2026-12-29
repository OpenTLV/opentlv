// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/import.h"
#include "opentlv/io/reader/tree_reader.h"
#include "opentlv/io/format_io.h"
#include "internal/storage.h"

/* In an unfinished sequence, only complete children contribute to their
 * parent's accumulated value. At END that value is measured once, so even
 * formats that reject an empty or partially filled container can be built.
 * The owner and the detached working tree may be different records.
 */
typedef struct import_state {
    opentlv_document_t *owner;
    opentlv_document_t *tree;
    opentlv_document_node_t *open;
    size_t depth;
} import_state_t;

static opentlv_result_t add_node(import_state_t *state, const opentlv_element_t *element,
                                 opentlv_kind_t kind, opentlv_form_t form,
                                 const opentlv_document_source_location_t *source)
{
    if (kind == OPENTLV_KIND_CONSTRUCTED && state->depth >= state->tree->max_depth) {
        return OPENTLV_ERR_DEPTH;
    }
    if (state->tree->nodes >= state->tree->max_nodes) {
        return OPENTLV_ERR_LIMIT;
    }
    /* An open node reserves its identifier, which every valid prefix contains.
     * Each finished child charges its complete extent to the document once. */
    size_t extent = element->tag.size;
    if (kind == OPENTLV_KIND_PRIMITIVE) {
        const opentlv_result_t result = opentlv_document_extent(
            &state->tree->home, &element->tag, element->value.size, kind, form, &extent);
        if (result != OPENTLV_OK) {
            return result;
        }
    }
    if (extent > state->tree->max_size - state->tree->size) {
        return OPENTLV_ERR_LIMIT;
    }
    opentlv_document_node_t *node;
    const opentlv_result_t result =
        opentlv_document_node_create(state->owner, element, kind, extent, source, &node);
    if (result != OPENTLV_OK) {
        return result;
    }
    node->form = form;
    opentlv_document_node_append(state->tree, state->open, node, 1);
    state->tree->size += extent;
    if (kind == OPENTLV_KIND_CONSTRUCTED) {
        state->open = node;
        ++state->depth;
    } else if (state->open) {
        state->open->value_size += extent;
    }
    return OPENTLV_OK;
}

static opentlv_result_t close_import(import_state_t *state,
                                     const opentlv_document_source_location_t *source)
{
    opentlv_document_node_t *node = state->open;
    if (!node) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_tag_t tag = {opentlv_document_node_bytes(node), node->tag_size};
    size_t extent;
    const opentlv_result_t result = opentlv_document_extent(
        &state->tree->home, &tag, node->value_size, node->kind, node->form, &extent);
    if (result != OPENTLV_OK) {
        return result;
    }
    const size_t framing = extent - node->value_size;
    const size_t extra = framing - node->tag_size;
    if (extra > state->tree->max_size - state->tree->size) {
        return OPENTLV_ERR_LIMIT;
    }
    state->tree->size += extra;
    node->framing_size = framing;
    if (source) {
        memcpy((uint8_t *)(node + 1) + node->tag_size, source, state->tree->location_size);
    }
    if (node->parent) {
        node->parent->value_size += extent;
    }
    state->open = node->parent;
    --state->depth;
    return OPENTLV_OK;
}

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
OPENTLV_NODISCARD static opentlv_kind_t event_element(const opentlv_event_t *event,
                                                      opentlv_element_t *element)
{
    *element = event->element;
    if (event->kind != OPENTLV_EVENT_KIND_BEGIN) {
        return OPENTLV_KIND_PRIMITIVE;
    }
    element->value.data = NULL;
    element->value.size = 0;
    return OPENTLV_KIND_CONSTRUCTED;
}

/* Close the innermost open node, if there is one. */
OPENTLV_NODISCARD static opentlv_result_t close_node(opentlv_document_node_t **open)
{
    if (!*open) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *open = (*open)->parent;
    return OPENTLV_OK;
}

/*
 * Check the limits in tree, allocate a node owned by document and append it.
 * For an edit, tree holds only the detached subtree. A constructed node
 * becomes the innermost open node. added is the node's initial encoded size.
 */
OPENTLV_NODISCARD static opentlv_result_t
append(opentlv_document_t *document, opentlv_document_t *tree, opentlv_document_node_t **open,
       const opentlv_element_t *element, opentlv_kind_t kind, size_t added,
       const opentlv_document_source_location_t *location)
{
    opentlv_result_t result =
        opentlv_document_check_limits(tree, *open, kind, added, 0, tree->nodes);
    if (result != OPENTLV_OK) {
        return result;
    }
    opentlv_document_node_t *node;
    result = opentlv_document_node_create(document, element, kind, added, location, &node);
    if (result != OPENTLV_OK) {
        return result;
    }
    (void)opentlv_document_resize(tree, *open, added, 0, 1);
    opentlv_document_node_append(tree, *open, node, 1);
    if (kind == OPENTLV_KIND_CONSTRUCTED) {
        *open = node;
    }
    return OPENTLV_OK;
}

/*
 * Append the reader's remaining events. Their locations are offset by base,
 * the position of the reader's input within the input of the import. The
 * reader's input ends within that input, so no location sum wraps.
 */
OPENTLV_NODISCARD static opentlv_result_t
read_events(opentlv_document_t *document, opentlv_document_t *tree, opentlv_tree_reader_t *reader,
            opentlv_document_node_t **open, size_t base, opentlv_result_t result)
{
    opentlv_event_t event;
    while (result == OPENTLV_OK &&
           (result = opentlv_tree_reader_next(reader, &event)) == OPENTLV_OK) {
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            result = close_node(open);
        } else {
            opentlv_element_t element;
            const opentlv_kind_t kind = event_element(&event, &element);
            /* The element lies within the input, so its encoding fits size_t.
             * A BEGIN adds only its header until its children arrive. */
            const opentlv_document_source_location_t location = {
                base + event.offset, tree->header_size + (size_t)event.element.value.size};
            const size_t added = tree->header_size + (size_t)element.value.size;
            result = append(document, tree, open, &element, kind, added, &location);
        }
    }
    return result == OPENTLV_END ? OPENTLV_OK : result;
}

opentlv_result_t opentlv_document_parse(const opentlv_document_options_t *options,
                                        const uint8_t *data, size_t size, opentlv_frame_t *frames,
                                        size_t capacity, opentlv_document_t **document)
{
    if (!options || !document || (!data && size != 0) || (!frames && capacity != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_t *created;
    opentlv_result_t result = opentlv_document_create(options, &created);
    if (result != OPENTLV_OK) {
        return result;
    }
    /* The document has validated every argument that initialization checks. */
    opentlv_tree_reader_t reader;
    result = opentlv_tree_reader_init(&reader, data, size, &created->home.fixed,
                                      &created->classifier, frames, capacity);
    opentlv_document_node_t *open = NULL;
    result = read_events(created, created, &reader, &open, 0, result);
    if (result != OPENTLV_OK) {
        opentlv_document_destroy(created);
        return result;
    }
    *document = created;
    return OPENTLV_OK;
}

/*
 * The root's full extent is known. reader will supply only its remaining
 * events, from a constructed value or from the rest of a selected element.
 * The root lies at offset 0 of the import's input, and the reader's input
 * starts at base within it.
 */
OPENTLV_NODISCARD static opentlv_result_t
import_subtree(opentlv_document_t *document, opentlv_document_node_t *parent,
               opentlv_document_node_t *before, opentlv_document_node_t *target,
               opentlv_tree_reader_t *reader, size_t base, const opentlv_element_t *root,
               opentlv_kind_t kind, const opentlv_document_node_t **output)
{
    const size_t removed = target ? opentlv_document_node_encoded_size(target) : 0;
    const size_t retained = document->nodes - (target ? opentlv_document_subtree_nodes(target) : 0);
    const size_t added = document->header_size + (size_t)root->value.size;
    opentlv_result_t result =
        opentlv_document_check_limits(document, parent, kind, added, removed, retained);
    if (result != OPENTLV_OK) {
        return result;
    }

    /*
     * The node budget includes the new root and every descendant. A
     * constructed node adds only its header when opened. Its children add
     * the bytes of its value, so the staged size grows to the full extent
     * already checked against the destination's size limit.
     */
    opentlv_document_t staged = *document;
    staged.first = NULL;
    staged.last = NULL;
    staged.nodes = 0;
    staged.size = 0;
    staged.max_size = added;
    staged.max_nodes -= retained;
    for (const opentlv_document_node_t *ancestor = parent; ancestor; ancestor = ancestor->parent) {
        --staged.max_depth;
    }

    opentlv_document_node_t *open = NULL;
    const size_t initial = kind == OPENTLV_KIND_CONSTRUCTED ? staged.header_size : added;
    const opentlv_document_source_location_t location = {0, added};
    result = append(document, &staged, &open, root, kind, initial, &location);
    if (result != OPENTLV_OK) {
        return result;
    }
    result = read_events(document, &staged, reader, &open, base, OPENTLV_OK);
    if (result != OPENTLV_OK) {
        opentlv_document_release_subtree(document, staged.first);
        return result;
    }

    (void)opentlv_document_resize(document, parent, staged.size, removed, 1);
    if (target) {
        opentlv_document_node_replace(document, target, staged.first, staged.nodes);
    } else {
        opentlv_document_node_link(document, parent, before, staged.first, staged.nodes);
    }
    ++document->revision;
    if (output) {
        *output = staged.first;
    }
    return OPENTLV_OK;
}

OPENTLV_NODISCARD static opentlv_result_t
import_constructed(opentlv_document_t *document, opentlv_document_node_t *parent,
                   opentlv_document_node_t *before, opentlv_document_node_t *target,
                   const opentlv_element_t *element, opentlv_frame_t *frames, size_t capacity,
                   const opentlv_document_node_t **output)
{
    if (!document->header_size) {
        return OPENTLV_ERR_UNSUPPORTED;
    }
    size_t encoded;
    opentlv_result_t result =
        opentlv_fixed_format_element_size(&document->home.fixed, element, &encoded);
    if (result != OPENTLV_OK) {
        return result;
    }
    opentlv_tree_reader_t reader;
    result =
        opentlv_tree_reader_init(&reader, element->value.data, encoded - document->header_size,
                                 &document->home.fixed, &document->classifier, frames, capacity);
    if (result != OPENTLV_OK) {
        return result;
    }
    opentlv_kind_t kind;
    result = opentlv_classifier_classify(&document->classifier, &element->tag, &kind);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (kind != OPENTLV_KIND_CONSTRUCTED) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    /* The reader's input is the value, which follows the root's header. */
    return import_subtree(document, parent, before, target, &reader, document->header_size, element,
                          kind, output);
}

opentlv_result_t opentlv_document_insert_constructed(opentlv_document_t *document,
                                                     const opentlv_document_node_t *parent,
                                                     const opentlv_document_node_t *before,
                                                     const opentlv_element_t *element,
                                                     opentlv_frame_t *frames, size_t capacity,
                                                     const opentlv_document_node_t **node)
{
    if (!document || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_invalid_position(document, parent, before)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return import_constructed(document, (opentlv_document_node_t *)parent,
                              (opentlv_document_node_t *)before, NULL, element, frames, capacity,
                              node);
}

opentlv_result_t opentlv_document_replace_constructed(opentlv_document_t *document,
                                                      const opentlv_document_node_t *node,
                                                      const opentlv_element_t *element,
                                                      opentlv_frame_t *frames, size_t capacity,
                                                      const opentlv_document_node_t **replacement)
{
    if (!document || !node || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return import_constructed(document, node->parent, NULL, (opentlv_document_node_t *)node,
                              element, frames, capacity, replacement);
}

opentlv_result_t opentlv_document_insert_subtree(opentlv_document_t *document,
                                                 const opentlv_document_node_t *parent,
                                                 const opentlv_document_node_t *before,
                                                 const uint8_t *data, size_t size,
                                                 opentlv_frame_t *frames, size_t capacity,
                                                 const opentlv_document_node_t **node)
{
    if (!document) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!document->header_size) {
        return OPENTLV_ERR_UNSUPPORTED;
    }
    opentlv_tree_reader_t reader;
    opentlv_result_t result = opentlv_tree_reader_init(&reader, data, size, &document->home.fixed,
                                                       &document->classifier, frames, capacity);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (opentlv_document_invalid_position(document, parent, before)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_event_t root;
    result = opentlv_tree_reader_next(&reader, &root);
    if (result != OPENTLV_OK) {
        return result == OPENTLV_END ? OPENTLV_ERR_INVALID_ARG : result;
    }
    if (root.element.value.size != size - document->header_size) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_kind_t kind =
        root.kind == OPENTLV_EVENT_KIND_BEGIN ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return import_subtree(document, (opentlv_document_node_t *)parent,
                          (opentlv_document_node_t *)before, NULL, &reader, 0, &root.element, kind,
                          node);
}

/*
 * The location of a caller's BEGIN or ELEMENT: its offset, over the header
 * and the declared value size. The element has passed
 * opentlv_fixed_format_element_size, so an ELEMENT's encoding fits size_t, but a
 * BEGIN's declared value size has not been checked.
 */
OPENTLV_NODISCARD static opentlv_result_t
event_location(const opentlv_document_t *document, const opentlv_event_t *event,
               opentlv_document_source_location_t *location)
{
    const opentlv_size_t declared = event->element.value.size;
    if (declared > SIZE_MAX - document->header_size) {
        return OPENTLV_ERR_OVERFLOW;
    }
    const size_t size = document->header_size + (size_t)declared;
    if (event->offset > SIZE_MAX - size) {
        return OPENTLV_ERR_OVERFLOW;
    }
    location->offset = event->offset;
    location->size = size;
    return OPENTLV_OK;
}

static opentlv_result_t own_builder(opentlv_document_t *document,
                                    opentlv_document_builder_t **builder)
{
    opentlv_document_builder_t *created =
        (opentlv_document_builder_t *)opentlv_document_allocate(document, sizeof *created);
    if (!created) {
        opentlv_document_destroy(document);
        return OPENTLV_ERR_ALLOCATION;
    }
    created->document = document;
    created->open = NULL;
    created->depth = 0;
    created->allocator = document->allocator;
    *builder = created;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_builder_create(const opentlv_document_options_t *options,
                                                 opentlv_document_builder_t **builder)
{
    if (!builder) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_t *document;
    const opentlv_result_t result = opentlv_document_create(options, &document);
    if (result != OPENTLV_OK) {
        return result;
    }
    return own_builder(document, builder);
}

opentlv_result_t
opentlv_document_builder_create_format(const opentlv_document_format_options_t *options,
                                       opentlv_document_builder_t **builder)
{
    if (!builder) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_t *document;
    const opentlv_result_t result = opentlv_document_create_format(options, &document);
    if (result != OPENTLV_OK) {
        return result;
    }
    return own_builder(document, builder);
}

void opentlv_document_builder_destroy(opentlv_document_builder_t *builder)
{
    if (!builder) {
        return;
    }
    /* Releasing the builder ends its record, so copy the allocator first. */
    const opentlv_allocator_t allocator = builder->allocator;
    opentlv_document_destroy(builder->document);
    allocator.release(allocator.context, builder, sizeof *builder);
}

static opentlv_result_t builder_add(opentlv_document_builder_t *builder,
                                    const opentlv_event_t *event,
                                    const opentlv_document_source_location_t *source,
                                    int infer_fixed, opentlv_form_t form)
{
    if (!builder || !event) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_t *document = builder->document;
    if (!document) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (source) {
        if (!source->size) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        if (source->offset > SIZE_MAX - source->size) {
            return OPENTLV_ERR_OVERFLOW;
        }
    }
    if (form != OPENTLV_FORM_DEFINITE) {
        if (event->kind != OPENTLV_EVENT_KIND_BEGIN) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        opentlv_measurement_t sizes;
        const opentlv_kind_t role = OPENTLV_KIND_CONSTRUCTED;
        const opentlv_result_t measured = opentlv_format_measure_form(
            &document->home, &event->element.tag, 0, &role, &form, &sizes);
        if (measured != OPENTLV_OK) {
            return measured;
        }
    }
    import_state_t state = {document, document, builder->open, builder->depth};
    if (event->kind == OPENTLV_EVENT_KIND_END) {
        if (document->header_size) {
            return close_node(&builder->open);
        }
        const opentlv_result_t result = close_import(&state, source);
        builder->open = state.open;
        builder->depth = state.depth;
        return result;
    }
    if (event->kind != OPENTLV_EVENT_KIND_BEGIN && event->kind != OPENTLV_EVENT_KIND_ELEMENT) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_element_t element;
    const opentlv_kind_t expected = event_element(event, &element);
    size_t added = 0;
    opentlv_result_t result =
        document->header_size
            ? opentlv_fixed_format_element_size(&document->home.fixed, &element, &added)
            : opentlv_value_validate(&element.value);
    if (result != OPENTLV_OK) {
        return result;
    }
    opentlv_document_source_location_t location = {0, 0};
    if (source) {
        location = *source;
    } else if (infer_fixed && document->location_size && document->header_size) {
        result = event_location(document, event, &location);
        if (result != OPENTLV_OK) {
            return result;
        }
    }
    opentlv_kind_t kind;
    result = opentlv_document_classify(document, &element.tag, &kind);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (kind != expected) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (!document->header_size) {
        result = add_node(&state, &element, kind, form, &location);
        builder->open = state.open;
        builder->depth = state.depth;
        return result;
    }
    return append(document, document, &builder->open, &element, kind, added, &location);
}

opentlv_result_t opentlv_document_builder_add(opentlv_document_builder_t *builder,
                                              const opentlv_event_t *event)
{
    return builder_add(builder, event, NULL, 1, OPENTLV_FORM_DEFINITE);
}

opentlv_result_t
opentlv_document_builder_add_source(opentlv_document_builder_t *builder,
                                    const opentlv_event_t *event,
                                    const opentlv_document_source_location_t *source)
{
    return builder_add(builder, event,
                       event && event->kind == OPENTLV_EVENT_KIND_END ? NULL : source, 0,
                       OPENTLV_FORM_DEFINITE);
}

opentlv_result_t opentlv_document_builder_add_form(opentlv_document_builder_t *builder,
                                                   const opentlv_event_t *event,
                                                   const opentlv_form_t *form,
                                                   const opentlv_document_source_location_t *source)
{
    return builder_add(builder, event, source, 0, form ? *form : OPENTLV_FORM_DEFINITE);
}

opentlv_result_t opentlv_document_builder_finish(opentlv_document_builder_t *builder,
                                                 opentlv_document_t **document)
{
    if (!builder || !document) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!builder->document || builder->open) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *document = builder->document;
    builder->document = NULL;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_source_location(const opentlv_document_t *document,
                                                  const opentlv_document_node_t *node,
                                                  opentlv_document_source_location_t *location)
{
    if (!document || !node || !location) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *location = opentlv_document_node_location(document, node);
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_source_span(const opentlv_document_t *document,
                                              const opentlv_document_node_t *node,
                                              opentlv_document_source_span_t *source)
{
    if (!source) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_source_location_t location;
    const opentlv_result_t result = opentlv_document_source_location(document, node, &location);
    if (result == OPENTLV_OK) {
        source->present = location.size != 0;
        source->location = location;
    }
    return result;
}

static opentlv_result_t read_roots(import_state_t *state, const uint8_t *data, size_t size,
                                   opentlv_read_frame_t *frames, size_t capacity, int single)
{
    opentlv_format_tree_reader_t reader;
    const opentlv_classifier_t *policy = &state->tree->classifier;
    opentlv_result_t result =
        opentlv_format_tree_reader_init(&reader, data, size, &state->tree->home,
                                        policy->classify ? policy : NULL, frames, capacity);
    opentlv_event_t event;
    while (result == OPENTLV_OK) {
        result = opentlv_format_tree_reader_next(&reader, &event, NULL);
        if (result == OPENTLV_END) {
            return single && !state->tree->first ? OPENTLV_ERR_INVALID_ARG : OPENTLV_OK;
        }
        if (result != OPENTLV_OK) {
            break;
        }
        const int begin = event.kind == OPENTLV_EVENT_KIND_BEGIN;
        const size_t end = reader.input.pos;
        if (single && !begin && event.depth == 0 && end != size) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        const opentlv_document_source_location_t source = {event.offset, end - event.offset};
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            result = close_import(state, &source);
        } else {
            result = add_node(state, &event.element,
                              begin ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE,
                              reader.observation.form, &source);
        }
    }
    return result;
}

opentlv_result_t opentlv_document_parse_format(const opentlv_document_format_options_t *options,
                                               const uint8_t *data, size_t size,
                                               opentlv_read_frame_t *frames, size_t capacity,
                                               opentlv_document_t **document)
{
    if (!document || (!data && size) || (!frames && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_t *created;
    opentlv_result_t result = opentlv_document_create_format(options, &created);
    if (result != OPENTLV_OK) {
        return result;
    }
    import_state_t state = {created, created, NULL, 0};
    result = read_roots(&state, data, size, frames, capacity, 0);
    if (result != OPENTLV_OK) {
        opentlv_document_destroy(created);
        return result;
    }
    *document = created;
    return OPENTLV_OK;
}

/* For a semantic constructed root, read only its supplied child sequence.
 * For a wire subtree, require one complete framed root. */
static opentlv_result_t import_edit(opentlv_document_t *document, opentlv_document_node_t *parent,
                                    opentlv_document_node_t *before,
                                    opentlv_document_node_t *target,
                                    const opentlv_element_t *container, const uint8_t *data,
                                    size_t size, opentlv_read_frame_t *frames, size_t capacity,
                                    const opentlv_document_node_t **out)
{
    if (opentlv_document_invalid_position(document, parent, before)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_document_t staged = *document;
    import_state_t state = {document, &staged, NULL, 0};
    staged.first = NULL;
    staged.last = NULL;
    staged.size = 0;
    staged.nodes = 0;
    const size_t retained = document->nodes - (target ? opentlv_document_subtree_nodes(target) : 0);
    staged.max_nodes -= retained;
    for (const opentlv_document_node_t *p = parent; p; p = p->parent) {
        --staged.max_depth;
    }

    opentlv_result_t result = OPENTLV_OK;
    if (container) {
        result = opentlv_value_validate(&container->value);
        if (result != OPENTLV_OK) {
            return result;
        }
        size = (size_t)container->value.size;
        data = container->value.data;
        opentlv_kind_t kind;
        result = opentlv_document_classify(document, &container->tag, &kind);
        if (result != OPENTLV_OK || kind != OPENTLV_KIND_CONSTRUCTED) {
            return result == OPENTLV_OK ? OPENTLV_ERR_INVALID_ARG : result;
        }
        if (document->header_size && container->tag.size != document->home.fixed.identifier.size) {
            return OPENTLV_ERR_INVALID_TAG_SIZE;
        }
        const opentlv_document_source_location_t none = {0, 0};
        result = add_node(&state, container, kind, OPENTLV_FORM_DEFINITE, &none);
    }
    if (result == OPENTLV_OK) {
        result = read_roots(&state, data, size, frames, capacity, !container);
    }
    if (result == OPENTLV_OK && container) {
        result = close_import(&state, NULL);
    }
    const size_t removed = target ? opentlv_document_node_encoded_size(target) : 0;
    if (result == OPENTLV_OK) {
        result = opentlv_document_resize(document, parent, staged.size, removed, 0);
    }
    if (result != OPENTLV_OK) {
        if (staged.first) {
            opentlv_document_release_subtree(document, staged.first);
        }
        return result;
    }
    (void)opentlv_document_resize(document, parent, staged.size, removed, 1);
    if (target) {
        opentlv_document_node_replace(document, target, staged.first, staged.nodes);
    } else {
        opentlv_document_node_link(document, parent, before, staged.first, staged.nodes);
    }
    ++document->revision;
    if (out) {
        *out = staged.first;
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_document_insert_subtree_format(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const uint8_t *data, size_t size,
    opentlv_read_frame_t *frames, size_t capacity, const opentlv_document_node_t **node)
{
    if (!document) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return import_edit(document, (opentlv_document_node_t *)parent,
                       (opentlv_document_node_t *)before, NULL, NULL, data, size, frames, capacity,
                       node);
}

opentlv_result_t opentlv_document_insert_constructed_format(
    opentlv_document_t *document, const opentlv_document_node_t *parent,
    const opentlv_document_node_t *before, const opentlv_element_t *element,
    opentlv_read_frame_t *frames, size_t capacity, const opentlv_document_node_t **node)
{
    if (!document || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return import_edit(document, (opentlv_document_node_t *)parent,
                       (opentlv_document_node_t *)before, NULL, element, NULL, 0, frames, capacity,
                       node);
}

opentlv_result_t opentlv_document_replace_constructed_format(
    opentlv_document_t *document, const opentlv_document_node_t *node,
    const opentlv_element_t *element, opentlv_read_frame_t *frames, size_t capacity,
    const opentlv_document_node_t **replacement)
{
    if (!document || !node || !element) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (opentlv_document_node_foreign(document, node)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return import_edit(document, node->parent, NULL, (opentlv_document_node_t *)node, element, NULL,
                       0, frames, capacity, replacement);
}
