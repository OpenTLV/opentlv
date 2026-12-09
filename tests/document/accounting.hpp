#ifndef OPENTLV_TEST_DOCUMENT_ACCOUNTING_HPP
#define OPENTLV_TEST_DOCUMENT_ACCOUNTING_HPP

#include "fixture.h"

#include <opentlv/document/document.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <vector>

namespace document_test {

// Recompute every node's encoded size from its children, independently of
// the sizes that the document maintains, and check each stored value and
// the node count. The walk keeps its own stack, so a deep tree cannot
// exhaust the thread's stack.
inline void expect_accounting(const opentlv_document_t *document)
{
    const auto inspect = [document](const opentlv_document_node_t *node) {
        fixture_node_t state{};
        fixture_inspect_node(document, node, &state);
        return state;
    };
    fixture_document_t state{};
    fixture_inspect_document(document, &state);
    struct open_node {
        const opentlv_document_node_t *node;
        size_t value; // Encoded size of the children measured so far.
    };
    std::vector<open_node> open; // Constructed ancestors of the next node.
    size_t size = 0, nodes = 0;
    const auto add = [&](size_t encoded) { (open.empty() ? size : open.back().value) += encoded; };
    for (auto node = state.first; node || !open.empty();) {
        if (!node) {
            // Every child of the innermost open node has been measured.
            const auto finished = open.back();
            open.pop_back();
            const auto parent = inspect(finished.node);
            EXPECT_EQ(finished.value, parent.value_size);
            add(state.header_size + finished.value);
            node = parent.next;
            continue;
        }
        const auto current = inspect(node);
        ++nodes;
        if (current.kind == OPENTLV_KIND_CONSTRUCTED) {
            open.push_back({node, 0});
            node = current.first_child;
            continue;
        }
        add(state.header_size + current.value_size);
        node = current.next;
    }
    EXPECT_EQ(size, state.size);
    EXPECT_EQ(nodes, state.nodes);
}

} // namespace document_test

#endif // OPENTLV_TEST_DOCUMENT_ACCOUNTING_HPP
