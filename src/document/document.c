// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/document/document.h"
#include "internal/storage.h"
#include <stdlib.h>

OPENTLV_NODISCARD static void *default_allocate(void *context, size_t size)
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

static const opentlv_allocator_t default_allocator = {default_allocate, default_release, NULL};

opentlv_result_t opentlv_document_create(const opentlv_document_options_t *options,
                                         opentlv_document_t **document)
{
    if (!options || !document || !options->classifier.classify) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_document_format_options_t generic = {{0},
                                                 options->classifier,
                                                 options->allocator,
                                                 options->max_depth,
                                                 options->max_nodes,
                                                 options->max_size,
                                                 options->flags};
    if (options->allocator && (!options->allocator->allocate || !options->allocator->release)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t result = opentlv_format_init_fixed(&generic.format, &options->format);
    return result == OPENTLV_OK ? opentlv_document_create_format(&generic, document) : result;
}

opentlv_result_t opentlv_document_create_format(const opentlv_document_format_options_t *options,
                                                opentlv_document_t **document)
{
    if (!options || !document) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_allocator_t *allocator = options->allocator;
    if (allocator && (!allocator->allocate || !allocator->release)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!options->format.ops) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (!(options->format.capabilities & OPENTLV_FORMAT_CAPABILITY_MEASURE)) {
        return OPENTLV_ERR_UNSUPPORTED;
    }
    if (!options->classifier.classify &&
        !(options->format.capabilities & OPENTLV_FORMAT_CAPABILITY_CLASSIFY)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    /* Fixed initialization already checked this sum before publishing the descriptor. */
    const size_t header_size =
        options->format.capabilities & OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN
            ? options->format.fixed.identifier.size + options->format.fixed.length.size
            : 0;
    if ((options->flags & ~(uint32_t)OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS) != 0) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    /* Without the flag, nodes reserve no location bytes. */
    const size_t location_size =
        (options->flags & (uint32_t)OPENTLV_DOCUMENT_FLAG_SOURCE_LOCATIONS) != 0
            ? sizeof(opentlv_document_source_location_t)
            : 0;
    /* Copy every option before calling the allocator. */
    const opentlv_document_t state = {
        options->format,
        options->classifier,
        allocator ? *allocator : default_allocator,
        options->format.stream && options->format.limits.max_depth < options->max_depth
            ? options->format.limits.max_depth
            : options->max_depth,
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
    opentlv_document_t *created =
        (opentlv_document_t *)state.allocator.allocate(state.allocator.context, sizeof *created);
    if (!created) {
        return OPENTLV_ERR_ALLOCATION;
    }
    *created = state;
    *document = created;
    return OPENTLV_OK;
}

void opentlv_document_destroy(opentlv_document_t *document)
{
    if (!document) {
        return;
    }
    opentlv_document_node_t *root = document->first;
    while (root) {
        opentlv_document_node_t *next = root->next;
        opentlv_document_release_subtree(document, root);
        root = next;
    }
    /* The record holds the allocator, so copy it before releasing the record. */
    const opentlv_allocator_t allocator = document->allocator;
    allocator.release(allocator.context, document, sizeof *document);
}

opentlv_result_t opentlv_document_revision(const opentlv_document_t *document, uint64_t *revision)
{
    if (!document || !revision) {
        return OPENTLV_ERR_NULL_ARG;
    }
    *revision = document->revision;
    return OPENTLV_OK;
}
