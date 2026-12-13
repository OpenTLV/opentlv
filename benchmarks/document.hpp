// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_BENCHMARK_DOCUMENT_HPP
#define OPENTLV_BENCHMARK_DOCUMENT_HPP

#include "structure.hpp"

#include <opentlv/document/document.h>
#include <opentlv/document/encode.h>
#include <opentlv/document/import.h>

#include <string>
#include <utility>
#include <vector>

// Document workloads: build, import, read and edit owned trees with the shapes
// of the structural streams. They are separate from the v1 flat catalog, so the
// flat performance protocol stays unchanged.
namespace opentlv_bench::document {

// parse_located parses with source locations, and the other imports without.
enum class operation {
    build,
    walk,
    find,
    encode,
    measure,
    encode_selected,
    erase,
    replace,
    parse,
    parse_located,
    builder,
    subtree
};

struct workload {
    operation op;
    tree::shape form;
    size_t count;

    std::string id() const;
};

std::vector<workload> workloads();
bool read_only(operation op);

// An allocator over malloc and free that counts the document's blocks.
struct counter {
    size_t requests = 0;
    size_t peak_bytes = 0;
    size_t fail_request = 0; // One-based request to reject, zero disables injection.
    size_t blocks = 0;       // Outstanding blocks.
    size_t bytes = 0;        // Bytes requested by the outstanding blocks.

    opentlv_allocator_t allocator() { return {allocate, release, this}; }
    static void *allocate(void *context, size_t size) noexcept;
    static void release(void *context, void *block, size_t size) noexcept;
};

// What one operation observed. nodes counts the nodes it inserted, visited,
// found, encoded or removed. bytes sums the header and payload bytes it read
// or wrote, and output points to the bytes that an encoding wrote.
struct observation {
    opentlv_result_t result = OPENTLV_ERR_INVALID_ARG;
    size_t nodes = SIZE_MAX;
    size_t bytes = SIZE_MAX;
    const uint8_t *output = nullptr;
};

// One workload: the structural stream whose tree the document holds, and
// the storage that the built document requested through a counting allocator.
class fixture {
public:
    explicit fixture(const workload &entry);
    fixture(const fixture &) = delete;
    fixture &operator=(const fixture &) = delete;

    const workload &entry() const { return entry_; }
    const tree::fixture &stream() const { return stream_; }
    // Nodes in the built document, and those that one operation processes.
    size_t nodes() const { return nodes_; }
    size_t processed() const;
    size_t empty_bytes() const { return empty_bytes_; }
    size_t document_bytes() const { return document_bytes_; }
    size_t document_blocks() const { return document_blocks_; }

    // An empty string means the run and the document it left match.
    std::string validate(const opentlv_document_t *document, const observation &seen) const;
    std::string validate_failed_edit(const opentlv_document_t *document) const;

private:
    workload entry_;
    tree::fixture stream_;
    size_t nodes_ = 0;
    size_t empty_bytes_ = 0;
    size_t document_bytes_ = 0;
    size_t document_blocks_ = 0;
    std::string failure_;
};

// The C99 calls for one prepared document. reset() creates or rebuilds the
// document outside the timed interval and run() performs the operation. An
// import creates its document in run(), and a builder is created, fed and
// destroyed there too. A null allocator selects the document's default.
class runner {
public:
    explicit runner(const fixture &data, const opentlv_allocator_t *allocator = nullptr);
    ~runner();
    runner(const runner &) = delete;
    runner &operator=(const runner &) = delete;

    opentlv_result_t reset();
    observation run();
    const opentlv_document_t *document() const { return document_; }
    // Release the document now, for allocation checks of destruction.
    void destroy();

private:
    opentlv_result_t build(observation *seen);

    const fixture &data_;
    opentlv_document_options_t options_;
    opentlv_element_t leaf_; // The stream's first primitive, which replace inserts.
    opentlv_document_t *document_ = nullptr;
    const opentlv_document_node_t *selected_ = nullptr;
    std::vector<opentlv_tag_t> probes_; // The container and leaf tags that find seeks.
    std::vector<const opentlv_document_node_t *>
        parents_;                         // Searched by find: null, then each container.
    std::vector<uint8_t> output_;         // Exactly the encoding, written by encode.
    std::vector<opentlv_frame_t> frames_; // One frame per level of nesting.
    // The offset and encoded size of each root, whose span subtree inserts.
    std::vector<std::pair<size_t, size_t>> roots_;
};

} // namespace opentlv_bench::document

#endif /* OPENTLV_BENCHMARK_DOCUMENT_HPP */
