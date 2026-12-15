#include "fixture.h"
#include "../../src/document/internal/storage.h"

opentlv_result_t fixture_insert(opentlv_document_t *document, const opentlv_document_node_t *parent,
                                const opentlv_document_node_t *before,
                                const opentlv_element_t *element, opentlv_kind_t kind,
                                const opentlv_document_node_t **node)
{
    opentlv_document_node_t *created;
    const opentlv_document_source_location_t none = {0, 0};
    const size_t payload = kind == OPENTLV_KIND_PRIMITIVE ? (size_t)element->value.size : 0;
    const opentlv_result_t result = opentlv_document_node_create(
        document, element, kind, document->header_size + payload, &none, &created);
    if (result != OPENTLV_OK) {
        return result;
    }
    /* The document owns its nodes, so it may modify them through its handles. */
    fixture_grow(document, parent, opentlv_document_node_encoded_size(created));
    opentlv_document_node_link(document, (opentlv_document_node_t *)parent,
                               (opentlv_document_node_t *)before, created, 1);
    *node = created;
    return OPENTLV_OK;
}

void fixture_release(opentlv_document_t *document, const opentlv_document_node_t *node)
{
    opentlv_document_node_t *target = (opentlv_document_node_t *)node;
    opentlv_document_node_t **first =
        target->parent ? &target->parent->first_child : &document->first;
    opentlv_document_node_t **last = target->parent ? &target->parent->last_child : &document->last;
    if (target->prev) {
        target->prev->next = target->next;
    } else {
        *first = target->next;
    }
    if (target->next) {
        target->next->prev = target->prev;
    } else {
        *last = target->prev;
    }
    opentlv_document_release_subtree(document, target);
}

void fixture_grow(opentlv_document_t *document, const opentlv_document_node_t *node, size_t extra)
{
    for (opentlv_document_node_t *ancestor = (opentlv_document_node_t *)node; ancestor;
         ancestor = ancestor->parent) {
        ancestor->value_size += extra;
    }
    document->size += extra;
}

void fixture_inspect_document(const opentlv_document_t *document, fixture_document_t *state)
{
    state->format = document->home.fixed;
    state->classifier = document->classifier;
    state->allocator = document->allocator;
    state->max_depth = document->max_depth;
    state->max_nodes = document->max_nodes;
    state->max_size = document->max_size;
    state->header_size = document->header_size;
    state->location_size = document->location_size;
    state->first = document->first;
    state->last = document->last;
    state->nodes = document->nodes;
    state->size = document->size;
    state->revision = document->revision;
}

void fixture_inspect_node(const opentlv_document_t *document, const opentlv_document_node_t *node,
                          fixture_node_t *state)
{
    const size_t tag_size = node->tag_size;
    state->document = node->document;
    state->parent = node->parent;
    state->prev = node->prev;
    state->next = node->next;
    state->first_child = node->first_child;
    state->last_child = node->last_child;
    state->value_size = node->value_size;
    state->kind = node->kind;
    state->element.tag.data = opentlv_document_node_bytes(node);
    state->element.tag.size = tag_size;
    state->element.value.data = NULL;
    state->element.value.size = 0;
    if (node->kind == OPENTLV_KIND_PRIMITIVE) {
        state->element.value.data = opentlv_document_node_bytes(node) + tag_size;
        state->element.value.size = node->value_size;
    }
    state->block = node;
    state->block_size = opentlv_document_node_block_size(document, node);
}

opentlv_document_t *fixture_builder_document(const opentlv_document_builder_t *builder)
{
    return builder->document;
}

const opentlv_document_node_t *fixture_builder_open(const opentlv_document_builder_t *builder)
{
    return builder->open;
}
