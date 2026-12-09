#ifndef OPENTLV_TEST_DOCUMENT_FIXTURE_H
#define OPENTLV_TEST_DOCUMENT_FIXTURE_H

#include <opentlv/document/document.h>
#include <opentlv/document/import.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A copy of a document's private record. */
typedef struct fixture_document {
    opentlv_fixed_format_t format;
    opentlv_classifier_t classifier;
    opentlv_allocator_t allocator;
    size_t max_depth;
    size_t max_nodes;
    size_t max_size;
    size_t header_size;
    size_t location_size;
    const opentlv_document_node_t *first;
    const opentlv_document_node_t *last;
    size_t nodes;
    size_t size;
    uint64_t revision;
} fixture_document_t;

/* A copy of a node's private record, with views of its owned bytes. */
typedef struct fixture_node {
    const opentlv_document_t *document;
    const opentlv_document_node_t *parent;
    const opentlv_document_node_t *prev;
    const opentlv_document_node_t *next;
    const opentlv_document_node_t *first_child;
    const opentlv_document_node_t *last_child;
    size_t value_size;
    opentlv_kind_t kind;
    opentlv_element_t element; /* A constructed node has an empty value with a null pointer. */
    const void *block;         /* Start of the node's single allocation. */
    size_t block_size;         /* Size that destruction passes to the allocator. */
} fixture_node_t;

/*
 * Copy element into a new node of the given kind and link it into parent
 * before before, using the internal storage helpers alone. Unlike a public
 * insertion, it neither validates nor classifies, checks no limits and keeps
 * the revision. Pass only elements and positions that the contract accepts.
 */
opentlv_result_t fixture_insert(opentlv_document_t *document, const opentlv_document_node_t *parent,
                                const opentlv_document_node_t *before,
                                const opentlv_element_t *element, opentlv_kind_t kind,
                                const opentlv_document_node_t **node);

/*
 * Unlink node from its parent, or from the roots, and its siblings, then
 * release it and its descendants with the internal storage helper. The
 * counts and ancestor sizes are left as they were, so only the links and
 * the allocator's outstanding blocks describe the tree afterwards.
 */
void fixture_release(opentlv_document_t *document, const opentlv_document_node_t *node);

/*
 * Add extra bytes to the value of the constructed node, to each of its
 * ancestors and to the document's size, as if the node held a child of
 * that encoded size that has no storage. The blocks and the node count are
 * unchanged, so erasing, replacing and destroying still release exactly the
 * allocated blocks. Edits near SIZE_MAX can then be tested without
 * allocating the bytes.
 */
void fixture_grow(opentlv_document_t *document, const opentlv_document_node_t *node, size_t extra);

void fixture_inspect_document(const opentlv_document_t *document, fixture_document_t *state);

void fixture_inspect_node(const opentlv_document_t *document, const opentlv_document_node_t *node,
                          fixture_node_t *state);

/* The unfinished document of builder, or null once finish has published it. */
opentlv_document_t *fixture_builder_document(const opentlv_document_builder_t *builder);

/* The innermost open node of builder, or null when no node is open. */
const opentlv_document_node_t *fixture_builder_open(const opentlv_document_builder_t *builder);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_TEST_DOCUMENT_FIXTURE_H */
