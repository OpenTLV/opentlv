// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/document.h"
#include "internal/storage.h"
#include <stdlib.h>

static void *default_allocate(void *context, size_t size)
{
    (void)context;
    return malloc(size);
}

static void default_release(void *context, void *block, size_t size)
{
    (void)context;
    (void)size;
    free(block);
}

static const tlv_allocator_t default_allocator = {default_allocate, default_release, NULL};

tlv_result_t tlv_document_create(const tlv_document_options_t *options, tlv_document_t **document)
{
    if (!options || !document || !options->classifier.classify) {
        return TLV_ERR_NULL_ARG;
    }
    const tlv_allocator_t *allocator = options->allocator;
    if (allocator && (!allocator->allocate || !allocator->release)) {
        return TLV_ERR_NULL_ARG;
    }
    size_t header_size;
    const tlv_result_t result = tlv_fixed_header_size(&options->format, &header_size);
    if (result != TLV_OK) {
        return result;
    }
    if ((options->flags & ~(uint32_t)TLV_DOCUMENT_SOURCE_LOCATIONS) != 0) {
        return TLV_ERR_INVALID_ARG;
    }
    /* Without the flag, nodes reserve no location bytes. */
    const size_t location_size = (options->flags & (uint32_t)TLV_DOCUMENT_SOURCE_LOCATIONS) != 0
                                     ? sizeof(tlv_source_location_t)
                                     : 0;
    /* Copy every option before calling the allocator. */
    const tlv_document_t state = {
        options->format,
        options->classifier,
        allocator ? *allocator : default_allocator,
        options->max_depth,
        options->max_nodes,
        options->max_size,
        header_size,
        location_size,
        NULL,
        NULL,
        0,
        0,
        0,
    };
    tlv_document_t *created =
        (tlv_document_t *)state.allocator.allocate(state.allocator.context, sizeof *created);
    if (!created) {
        return TLV_ERR_ALLOCATION;
    }
    *created = state;
    *document = created;
    return TLV_OK;
}

void tlv_document_destroy(tlv_document_t *document)
{
    if (!document) {
        return;
    }
    tlv_node_t *root = document->first;
    while (root) {
        tlv_node_t *next = root->next;
        release_subtree(document, root);
        root = next;
    }
    /* The record holds the allocator, so copy it before releasing the record. */
    const tlv_allocator_t allocator = document->allocator;
    allocator.release(allocator.context, document, sizeof *document);
}

tlv_result_t tlv_document_revision(const tlv_document_t *document, uint64_t *revision)
{
    if (!document || !revision) {
        return TLV_ERR_NULL_ARG;
    }
    *revision = document->revision;
    return TLV_OK;
}
