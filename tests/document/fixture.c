#include "fixture.h"
#include "../../src/document/internal/storage.h"

tlv_result_t fixture_insert(tlv_document_t *document, const tlv_node_t *parent,
                            const tlv_node_t *before, const tlv_element_t *element, tlv_kind_t kind,
                            const tlv_node_t **node)
{
    tlv_node_t *created;
    const tlv_source_location_t none = {0, 0};
    const tlv_result_t result = node_create(document, element, kind, &none, &created);
    if (result != TLV_OK) {
        return result;
    }
    /* The document owns its nodes, so it may modify them through its handles. */
    node_link(document, (tlv_node_t *)parent, (tlv_node_t *)before, created, 1);
    *node = created;
    return TLV_OK;
}

void fixture_release(tlv_document_t *document, const tlv_node_t *node)
{
    tlv_node_t *target = (tlv_node_t *)node;
    tlv_node_t **first = target->parent ? &target->parent->first_child : &document->first;
    tlv_node_t **last = target->parent ? &target->parent->last_child : &document->last;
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
    release_subtree(document, target);
}

void fixture_grow(tlv_document_t *document, const tlv_node_t *node, size_t extra)
{
    for (tlv_node_t *ancestor = (tlv_node_t *)node; ancestor; ancestor = ancestor->parent) {
        ancestor->value_size += extra;
    }
    document->size += extra;
}

void fixture_inspect_document(const tlv_document_t *document, fixture_document_t *state)
{
    state->format = document->format;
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

void fixture_inspect_node(const tlv_document_t *document, const tlv_node_t *node,
                          fixture_node_t *state)
{
    const size_t tag_size = document->format.identifier.size;
    state->document = node->document;
    state->parent = node->parent;
    state->prev = node->prev;
    state->next = node->next;
    state->first_child = node->first_child;
    state->last_child = node->last_child;
    state->value_size = node->value_size;
    state->kind = node->kind;
    state->element.tag.data = node_bytes(node);
    state->element.tag.size = tag_size;
    state->element.value.data = NULL;
    state->element.value.size = 0;
    if (node->kind == TLV_KIND_PRIMITIVE) {
        state->element.value.data = node_bytes(node) + tag_size;
        state->element.value.size = node->value_size;
    }
    state->block = node;
    state->block_size = node_block_size(document, node);
}

tlv_document_t *fixture_builder_document(const tlv_document_builder_t *builder)
{
    return builder->document;
}

const tlv_node_t *fixture_builder_open(const tlv_document_builder_t *builder)
{
    return builder->open;
}
