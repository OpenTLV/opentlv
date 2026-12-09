#ifndef OPENTLV_TEST_INTEGRATION_DOCUMENT_MODEL_HPP
#define OPENTLV_TEST_INTEGRATION_DOCUMENT_MODEL_HPP

// Executable statement of the Document contract in docs/document.md. The
// model keeps its tree in vectors, recomputes every encoded size from the
// nodes it holds, and predicts the result of each edit and lookup in the
// documented order. It uses neither the Document sources nor Core sizing,
// so a shared mistake would have to be made twice.

#include <opentlv/core/element.h>
#include <opentlv/core/formats/fixed.h>
#include <opentlv/core/result.h>
#include <opentlv/core/structure.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace document_model {

using bytes = std::vector<uint8_t>;

// A null parent, position or match, and the parent of a root.
constexpr size_t none = SIZE_MAX;

// The first tag byte selects the classifier's answer. Tags 20 to 2F are
// constructed, F0 to F2 make the classifier misbehave and every other tag
// is primitive.
constexpr uint8_t rejected = 0xF0;     // The classifier returns OPENTLV_ERR_NESTING.
constexpr uint8_t ends = 0xF1;         // The classifier returns OPENTLV_END.
constexpr uint8_t unclassified = 0xF2; // The classifier stores no kind.

// The classifier that every document under test uses. Its context counts
// the calls.
inline opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    ++*static_cast<size_t *>(context);
    switch (tag->data[0]) {
    case rejected:
        return OPENTLV_ERR_NESTING;
    case ends:
        return OPENTLV_END;
    case unclassified:
        return OPENTLV_OK;
    default:
        *kind = (tag->data[0] & 0xF0) == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
        return OPENTLV_OK;
    }
}

// The predicted result of an edit, and whether the edit reaches the
// classifier, which it then calls exactly once.
struct prediction {
    opentlv_result_t result;
    bool classified;
};

struct node {
    bytes tag;
    bytes payload; // Empty for a constructed node.
    opentlv_kind_t kind;
    size_t parent; // none for a root.
    std::vector<size_t> children;
    bool live;
};

// Node ids count insertions from zero and are never reused, so an id names
// one node for the model's lifetime, like a valid handle.
class model {
public:
    model(const opentlv_fixed_format_t &format, size_t max_depth, size_t max_nodes, size_t max_size)
        : tag_width_(format.identifier.size), header_(format.identifier.size + format.length.size),
          length_limit_(format.length.size >= 8 ? UINT64_MAX
                                                : (uint64_t{1} << (8 * format.length.size)) - 1),
          max_depth_(max_depth), max_nodes_(max_nodes), max_size_(max_size)
    {
    }

    size_t tag_width() const { return tag_width_; }
    uint64_t header() const { return header_; }
    uint64_t length_limit() const { return length_limit_; }
    size_t max_size() const { return max_size_; }
    uint64_t revision() const { return revision_; }
    size_t live_nodes() const { return live_; }
    const node &at(size_t id) const { return nodes_[id]; }
    size_t count() const { return nodes_.size(); }

    // The children of parent, or the roots when parent is none.
    const std::vector<size_t> &children(size_t parent) const
    {
        return parent == none ? roots_ : nodes_[parent].children;
    }

    std::vector<size_t> live_ids() const
    {
        std::vector<size_t> ids;
        for (size_t id = 0; id < nodes_.size(); ++id) {
            if (nodes_[id].live) {
                ids.push_back(id);
            }
        }
        return ids;
    }

    // The root that contains id.
    size_t outermost(size_t id) const
    {
        while (nodes_[id].parent != none) {
            id = nodes_[id].parent;
        }
        return id;
    }

    // Constructed ancestors of id. A root has depth 0.
    size_t depth(size_t id) const
    {
        size_t levels = 0;
        for (size_t ancestor = nodes_[id].parent; ancestor != none;
             ancestor = nodes_[ancestor].parent) {
            ++levels;
        }
        return levels;
    }

    // id and its descendants, parents before children.
    std::vector<size_t> subtree(size_t id) const
    {
        std::vector<size_t> found{id};
        for (size_t i = 0; i < found.size(); ++i) {
            const auto &children = nodes_[found[i]].children;
            found.insert(found.end(), children.begin(), children.end());
        }
        return found;
    }

    // Bytes that id and its descendants occupy in the encoding: one header
    // per node plus every primitive payload. The walk reuses one stack, so
    // measuring a large tree does not allocate.
    uint64_t encoded_size(size_t id) const
    {
        uint64_t total = 0;
        pending_.assign(1, id);
        while (!pending_.empty()) {
            const auto &member = nodes_[pending_.back()];
            pending_.pop_back();
            total += header_ + member.payload.size();
            pending_.insert(pending_.end(), member.children.begin(), member.children.end());
        }
        return total;
    }

    // The whole encoding: every live node's header and payload.
    uint64_t encoded_size() const
    {
        uint64_t total = 0;
        for (const auto &member : nodes_) {
            total += member.live ? header_ + member.payload.size() : 0;
        }
        return total;
    }

    prediction insert_result(size_t parent, size_t before, const opentlv_element_t &element) const
    {
        if ((parent != none && nodes_[parent].kind != OPENTLV_KIND_CONSTRUCTED) ||
            (before != none && nodes_[before].parent != parent)) {
            return {OPENTLV_ERR_INVALID_ARG, false};
        }
        return predict(parent, element, none);
    }

    prediction replace_result(size_t id, const opentlv_element_t &element) const
    {
        return predict(nodes_[id].parent, element, id);
    }

    // The lookup result and match for a valid tag pointer.
    opentlv_result_t find_result(size_t parent, size_t after, const opentlv_tag_t &tag,
                                 size_t &match) const
    {
        if (after != none && nodes_[after].parent != parent) {
            return OPENTLV_ERR_INVALID_ARG;
        }
        if (!tag.data && tag.size != 0) {
            return OPENTLV_ERR_NULL_ARG;
        }
        // A format's tag width is positive, so a null tag never has it.
        if (!tag.data || tag.size != tag_width_) {
            return OPENTLV_ERR_INVALID_TAG_SIZE;
        }
        const auto &siblings = children(parent);
        size_t i = 0;
        if (after != none) {
            while (siblings[i] != after) {
                ++i;
            }
            ++i;
        }
        for (; i < siblings.size(); ++i) {
            // Every stored tag has the width that tag was checked against.
            if (std::memcmp(nodes_[siblings[i]].tag.data(), tag.data, tag.size) == 0) {
                match = siblings[i];
                return OPENTLV_OK;
            }
        }
        match = none;
        return OPENTLV_OK;
    }

    // Apply an edit that the document has completed. The model keeps copies
    // of the bytes, taken before the edit.
    size_t insert(size_t parent, size_t before, const bytes &tag, const bytes &payload)
    {
        const size_t id = add(parent, tag, payload);
        auto &siblings = parent == none ? roots_ : nodes_[parent].children;
        const auto offset = before == none ? siblings.end() - siblings.begin()
                                           : position(siblings, before) - siblings.begin();
        siblings.insert(siblings.begin() + offset, id);
        ++revision_;
        return id;
    }

    // Append a node that an import builds. Building is not an edit, so the
    // revision stays where it is and a published document starts at 0.
    size_t load(size_t parent, const bytes &tag, const bytes &payload)
    {
        const size_t id = add(parent, tag, payload);
        (parent == none ? roots_ : nodes_[parent].children).push_back(id);
        return id;
    }

    size_t replace(size_t id, const bytes &tag, const bytes &payload)
    {
        const size_t parent = nodes_[id].parent;
        const size_t created = add(parent, tag, payload);
        auto &siblings = parent == none ? roots_ : nodes_[parent].children;
        *position(siblings, id) = created;
        drop(id);
        ++revision_;
        return created;
    }

    void erase(size_t id)
    {
        const size_t parent = nodes_[id].parent;
        auto &siblings = parent == none ? roots_ : nodes_[parent].children;
        siblings.erase(position(siblings, id));
        drop(id);
        ++revision_;
    }

private:
    static std::vector<size_t>::iterator position(std::vector<size_t> &siblings, size_t id)
    {
        auto it = siblings.begin();
        while (*it != id) {
            ++it;
        }
        return it;
    }

    size_t add(size_t parent, const bytes &tag, const bytes &payload)
    {
        const auto kind =
            (tag[0] & 0xF0) == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
        nodes_.push_back({tag, payload, kind, parent, {}, true});
        ++live_;
        return nodes_.size() - 1;
    }

    // Mark id and its descendants removed. Their ids are never reused.
    void drop(size_t id)
    {
        for (const size_t member : subtree(id)) {
            nodes_[member].live = false;
            --live_;
        }
    }

    // The contract's failure precedence after the argument checks, for a
    // node under parent that replaces removed, or is inserted when removed
    // is none.
    prediction predict(size_t parent, const opentlv_element_t &element, size_t removed) const
    {
        // 3. The element, in the order of opentlv_fixed_format_element_size.
        if (!element.tag.data && element.tag.size != 0) {
            return {OPENTLV_ERR_NULL_ARG, false};
        }
        // A format's tag width is positive, so a null tag never has it.
        if (!element.tag.data || element.tag.size != tag_width_) {
            return {OPENTLV_ERR_INVALID_TAG_SIZE, false};
        }
        if (!element.value.data && element.value.size != 0) {
            return {OPENTLV_ERR_NULL_ARG, false};
        }
        if (element.value.size > length_limit_) {
            return {OPENTLV_ERR_INVALID_LENGTH, false};
        }
        // 4. Classification, then a constructed tag's value.
        opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
        switch (element.tag.data[0]) {
        case rejected:
            return {OPENTLV_ERR_NESTING, true};
        case ends:
        case unclassified:
            return {OPENTLV_ERR_INVALID_ARG, true};
        default:
            if ((element.tag.data[0] & 0xF0) == 0x20) {
                kind = OPENTLV_KIND_CONSTRUCTED;
            }
        }
        if (kind == OPENTLV_KIND_CONSTRUCTED && element.value.size != 0) {
            return {OPENTLV_ERR_INVALID_ARG, true};
        }
        // 5. Depth.
        const size_t depth = parent == none ? 0 : this->depth(parent) + 1;
        if (kind == OPENTLV_KIND_CONSTRUCTED && depth >= max_depth_) {
            return {OPENTLV_ERR_DEPTH, true};
        }
        // 6. The outermost ancestor's length field.
        const uint64_t added = header_ + (kind == OPENTLV_KIND_PRIMITIVE ? element.value.size : 0);
        const uint64_t dropped = removed == none ? 0 : encoded_size(removed);
        if (parent != none) {
            const uint64_t value = encoded_size(outermost(parent)) - header_;
            if (value - dropped + added > length_limit_) {
                return {OPENTLV_ERR_INVALID_LENGTH, true};
            }
        }
        // 7. Live nodes, then the encoding's size.
        const size_t removed_nodes = removed == none ? 0 : subtree(removed).size();
        if (live_ - removed_nodes + 1 > max_nodes_) {
            return {OPENTLV_ERR_LIMIT, true};
        }
        if (encoded_size() - dropped + added > max_size_) {
            return {OPENTLV_ERR_LIMIT, true};
        }
        return {OPENTLV_OK, true};
    }

    size_t tag_width_;
    uint64_t header_;
    uint64_t length_limit_;
    size_t max_depth_;
    size_t max_nodes_;
    size_t max_size_;
    std::vector<node> nodes_;
    std::vector<size_t> roots_;
    size_t live_ = 0;
    uint64_t revision_ = 0;
    mutable std::vector<size_t> pending_; // The walk stack of encoded_size.
};

} // namespace document_model

#endif // OPENTLV_TEST_INTEGRATION_DOCUMENT_MODEL_HPP
