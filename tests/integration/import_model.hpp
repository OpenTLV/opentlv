#ifndef OPENTLV_TEST_INTEGRATION_IMPORT_MODEL_HPP
#define OPENTLV_TEST_INTEGRATION_IMPORT_MODEL_HPP

// Executable statement of the import contract in docs/document-import.md.
// The builder predicts the result of each event with the Document model, in
// the documented order, and adds the nodes of the events it accepts. Parsing
// passes it each event of the reference reader as it is read. Neither uses
// the Document or IO sources, so the implementation cannot share a mistake
// with them.

#include "document_model.hpp"
#include "structure_model.hpp"

#include <opentlv/core/element.h>
#include <opentlv/core/formats/fixed.h>
#include <opentlv/core/result.h>
#include <opentlv/core/structure.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace import_model {

using document_model::bytes;
using document_model::none;

// The answers of document_model::classify, read from the first tag byte.
inline bool misclassified(const opentlv_tag_t &tag)
{
    return tag.data[0] == document_model::rejected || tag.data[0] == document_model::ends ||
           tag.data[0] == document_model::unclassified;
}

inline bool constructed(const opentlv_tag_t &tag)
{
    return (tag.data[0] & 0xF0) == 0x20;
}

// A builder whose tree holds the nodes of every accepted event. The tree uses
// document_model::classify, so every format must give tags at least one byte.
class builder {
public:
    builder(const opentlv_fixed_format_t &format, size_t max_depth, size_t max_nodes,
            size_t max_size)
        : tree_(format, max_depth, max_nodes, max_size)
    {
    }

    // The document that finish publishes. Its revision is 0, because the
    // builder loads nodes and never edits them.
    const document_model::model &tree() const { return tree_; }
    size_t open() const { return open_; } // The innermost open node, or none.
    bool finished() const { return finished_; }
    // Classifier calls that the added events made. Parsing reuses the
    // reader's kind, so a parse makes only the reader's calls.
    size_t classifications() const { return classifications_; }

    // Predict the event's result and apply the event when it succeeds. With
    // refuse, the allocator returns null for the event's node.
    opentlv_result_t add(const opentlv_event_t &event, bool refuse = false)
    {
        if (finished_) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            if (open_ == none) {
                return OPENTLV_ERR_INVALID_ARG;
            }
            open_ = tree_.at(open_).parent;
            return OPENTLV_OK;
        }
        if (event.kind != OPENTLV_EVENT_KIND_BEGIN && event.kind != OPENTLV_EVENT_KIND_ELEMENT) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        const bool begin = event.kind == OPENTLV_EVENT_KIND_BEGIN;
        // The value of a BEGIN is a reader output, which the builder ignores.
        opentlv_element_t element = event.element;
        if (begin) {
            element.value = {nullptr, 0};
        }
        // Appending to the innermost open node is an insertion at its end.
        const auto predicted = tree_.insert_result(open_, none, element);
        classifications_ += predicted.classified ? 1 : 0;
        // A tag of the other kind fails after classification, before depth.
        if (predicted.classified && !misclassified(element.tag) &&
            constructed(element.tag) != begin) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        if (predicted.result != OPENTLV_OK) {
            return predicted.result;
        }
        if (refuse) {
            return OPENTLV_ERR_ALLOCATION;
        }
        const uint8_t *tag = element.tag.data;
        const uint8_t *payload = element.value.data;
        const size_t id =
            tree_.load(open_, bytes(tag, tag + element.tag.size),
                       bytes(payload, payload + static_cast<size_t>(element.value.size)));
        if (begin) {
            open_ = id;
        }
        return OPENTLV_OK;
    }

    opentlv_result_t finish()
    {
        if (finished_ || open_ != none) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        finished_ = true;
        return OPENTLV_OK;
    }

private:
    document_model::model tree_;
    size_t open_ = none;
    bool finished_ = false;
    size_t classifications_ = 0;
};

// Passed as refused, it makes the allocator refuse the document's record.
constexpr size_t record = SIZE_MAX - 1;

struct parse_result {
    opentlv_result_t result;
    size_t accepted; // Events added before the result.
    builder built;   // Its tree is the published document when result is OPENTLV_OK.
};

// Parse input with a workspace of capacity frames. The allocator refuses the
// node of event refused, the record, or nothing when refused is none. Each
// event is added as soon as it is read, so the classifier sees the elements
// up to the first failure, each once, and nothing after it.
inline parse_result parse(const bytes &input, const opentlv_fixed_format_t &format,
                          const opentlv_classifier_t &classifier, size_t capacity, size_t max_depth,
                          size_t max_nodes, size_t max_size, size_t refused = none)
{
    builder built(format, max_depth, max_nodes, max_size);
    if (refused == record) {
        return {OPENTLV_ERR_ALLOCATION, 0, built};
    }
    structure_model::reader reader(input, format, classifier, capacity);
    opentlv_event_t event{};
    opentlv_diagnostic_t diagnostic{};
    size_t accepted = 0;
    for (;;) {
        const opentlv_result_t read = reader.next(event, diagnostic);
        if (read == OPENTLV_END) {
            break;
        }
        const opentlv_result_t result =
            read == OPENTLV_OK ? built.add(event, accepted == refused) : read;
        if (result != OPENTLV_OK) {
            return {result, accepted, built};
        }
        ++accepted;
    }
    // The reader ends with no element open, so finishing always succeeds.
    const opentlv_result_t finished = built.finish();
    return {finished, accepted, built};
}

// The tree's events in depth-first order, the events of the document's encoding.
inline std::vector<opentlv_event_t> events(const document_model::model &tree)
{
    std::vector<opentlv_event_t> out;
    std::vector<std::pair<size_t, size_t>> open; // A constructed node and its next child.
    const auto visit = [&tree, &out, &open](size_t id) {
        const auto &node = tree.at(id);
        const opentlv_element_t element{{node.tag.data(), node.tag.size()},
                                        {node.payload.data(), node.payload.size()}};
        const bool begin = node.kind == OPENTLV_KIND_CONSTRUCTED;
        out.push_back({begin ? OPENTLV_EVENT_KIND_BEGIN : OPENTLV_EVENT_KIND_ELEMENT, open.size(),
                       0, element});
        if (begin) {
            open.emplace_back(id, 0);
        }
    };
    for (const size_t root : tree.children(none)) {
        visit(root);
        while (!open.empty()) {
            const auto &children = tree.at(open.back().first).children;
            const size_t next = open.back().second++;
            if (next == children.size()) {
                open.pop_back();
                out.push_back({OPENTLV_EVENT_KIND_END, open.size(), 0, {}});
            } else {
                visit(children[next]);
            }
        }
    }
    return out;
}

inline std::string hex(const uint8_t *data, size_t size)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < size; ++i) {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 0x0F];
    }
    return out;
}

// Depth-first events in wire order: a primitive is tag=payload and a
// constructed element lists its children in brackets, so the documented
// input is "20[01=AA 21[]] 02=".
inline std::string describe(const std::vector<opentlv_event_t> &events)
{
    std::string out;
    bool separate = false;
    for (const opentlv_event_t &event : events) {
        if (event.kind == OPENTLV_EVENT_KIND_END) {
            out += ']';
            separate = true;
            continue;
        }
        const opentlv_element_t &element = event.element;
        out += separate ? " " : "";
        out += hex(element.tag.data, element.tag.size);
        if (event.kind == OPENTLV_EVENT_KIND_BEGIN) {
            out += '[';
            separate = false;
        } else {
            out += '=' + hex(element.value.data, static_cast<size_t>(element.value.size));
            separate = true;
        }
    }
    return out;
}

// The document's encoding, as the reference writer produces it.
inline structure_model::encoding encode(const document_model::model &tree,
                                        const opentlv_fixed_format_t &format,
                                        const opentlv_classifier_t &classifier)
{
    return structure_model::write(events(tree), format, classifier, SIZE_MAX);
}

} // namespace import_model

#endif // OPENTLV_TEST_INTEGRATION_IMPORT_MODEL_HPP
