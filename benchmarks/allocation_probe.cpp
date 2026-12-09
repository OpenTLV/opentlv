// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "document.hpp"
#include "fixtures.hpp"
#include "structure.hpp"
#include "timing.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <type_traits>
#include <vector>

// The debugger marks an allocator entry only while a measured call is active.
extern "C" {
volatile int opentlv_allocation_active = 0;
volatile int opentlv_allocation_seen = 0;
}

namespace {
using namespace opentlv_bench;
namespace tree = opentlv_bench::tree;
namespace doc = opentlv_bench::document;

constexpr auto control_alignment = std::align_val_t{64};

// Each allocation control owns its block and releases it with the matching deallocator.
struct free_block {
    void operator()(void *block) const noexcept { std::free(block); }
};
struct delete_block {
    void operator()(void *block) const noexcept { ::operator delete(block); }
};
struct delete_array_block {
    void operator()(void *block) const noexcept { ::operator delete[](block); }
};
struct delete_aligned_block {
    void operator()(void *block) const noexcept { ::operator delete(block, control_alignment); }
};
using c_block = std::unique_ptr<void, free_block>;

template<class Call> bool allocated(Call call)
{
    opentlv_allocation_seen = 0;
    opentlv_allocation_active = 1;
    call();
    opentlv_allocation_active = 0;
    return opentlv_allocation_seen != 0;
}

bool check_controls()
{
    // Volatile function pointers preserve deliberate allocator calls at -O3.
    auto *volatile allocate = &std::malloc;
    auto *volatile zero_allocate = &std::calloc;
    auto *volatile resize = &std::realloc;
    using new_function = void *(*)(std::size_t);
    volatile new_function scalar_new = &::operator new;
    volatile new_function array_new = &::operator new[];
    using aligned_new_function = void *(*)(std::size_t, std::align_val_t);
    volatile aligned_new_function aligned_new = &::operator new;

    const c_block held(allocate(8));
    const bool empty = allocated([] {});
    c_block block;
    const bool malloc_seen = allocated([&] { block.reset(allocate(8)); });
    void *resized = nullptr;
    const bool realloc_seen = allocated([&] { resized = resize(block.get(), 16); });
    if (resized != nullptr) {
        // realloc() has released the original block. On failure the block keeps its owner.
        static_cast<void>(block.release());
        block.reset(resized);
    }
    c_block zeroed;
    const bool calloc_seen = allocated([&] { zeroed.reset(zero_allocate(1, 8)); });
    std::unique_ptr<void, delete_block> scalar;
    const bool new_seen = allocated([&] { scalar.reset(scalar_new(8)); });
    std::unique_ptr<void, delete_array_block> array;
    const bool array_seen = allocated([&] { array.reset(array_new(8)); });
    std::unique_ptr<void, delete_aligned_block> aligned;
    const bool aligned_seen = allocated([&] { aligned.reset(aligned_new(64, control_alignment)); });
    if (!held || !block || resized == nullptr || !zeroed) {
        std::cerr << "Allocation controls failed: malloc, realloc or calloc returned null\n";
        return false;
    }
    if (empty || !malloc_seen || !calloc_seen || !realloc_seen || !new_seen || !array_seen ||
        !aligned_seen) {
        std::cerr
            << "Allocation controls failed (empty/malloc/calloc/realloc/new/new[]/aligned new): "
            << empty << '/' << malloc_seen << '/' << calloc_seen << '/' << realloc_seen << '/'
            << new_seen << '/' << array_seen << '/' << aligned_seen << '\n';
        return false;
    }
    return true;
}

bool check_core_views()
{
    namespace core = opentlv::core;
    const uint8_t byte = 0xaa;
    for (bool valid : {true, false}) {
        const uint8_t *data = valid ? &byte : nullptr;
        const auto expected = valid ? TLV_OK : TLV_ERR_NULL_ARG;
        const auto category = valid ? TLV_CATEGORY_SUCCESS : TLV_CATEGORY_INVALID_ARGUMENT;
        tlv_value_t native{};
        core::value_view typed{};
        tlv_result_category_t c_category;
        core::category cpp_category;
        tlv_result_t c_result;
        core::result cpp_result;
        const bool heap = allocated([&] {
            c_category = tlv_result_category(expected);
            cpp_category = core::result_category(core::from_c(expected));
            c_result = tlv_value_init(data, 1, &native);
            cpp_result = core::make_value_view(data, 1, typed);
        });
        if (heap || c_category != category || core::to_c(cpp_category) != category ||
            c_result != expected || core::to_c(cpp_result) != expected || native.data != data ||
            typed.data != data || native.size != (valid ? 1u : 0u) || typed.size != native.size) {
            std::cerr << "Core result classification or value view failed (valid=" << valid
                      << ", heap allocation=" << heap << ")\n";
            return false;
        }
    }
    return true;
}

template<class Adapter> bool check(const workload &entry, const fixture &data, const char *language)
{
    auto destination = fixture::initial_destination();
    Adapter adapter(entry.operation, data.input(), destination.bytes.data() + data.data_offset(),
                    fixture::initial_output());
    tlv_result_t initialized;
    tlv_result_t result = TLV_END;
    const bool heap = allocated([&] {
        initialized = adapter.reset_cursor();
        if (initialized == TLV_OK) {
            result = adapter.run();
        }
    });
    if (initialized != TLV_OK) {
        std::cerr << language << '/' << entry.id() << " failed: cursor initialization\n";
        return false;
    }
    const auto mismatch = data.validate(adapter.output(result), destination);
    if (heap || !mismatch.empty()) {
        std::cerr << language << '/' << entry.id()
                  << " failed: " << (heap ? "heap allocation" : mismatch) << '\n';
        return false;
    }
    return true;
}

// Initialize and run each structural operation inside the allocation window.
// The runners prepare their storage beforehand, and validation follows the window.
template<class Runner> bool check_tree(const tree::fixture &data, const char *language)
{
    std::vector<uint8_t> output(data.wire().size() + 1, 0xcc);
    Runner runner(data, output.data());
    tlv_result_t initialized = TLV_END;
    tree::observation seen;
    const bool heap = allocated([&] {
        initialized = runner.reset();
        if (initialized == TLV_OK) {
            seen = runner.run();
        }
    });
    const auto mismatch = initialized == TLV_OK ? data.validate(seen, {}, output)
                                                : std::string("cursor initialization");
    if (heap || !mismatch.empty()) {
        std::cerr << language << '/' << data.entry().id()
                  << " failed: " << (heap ? "heap allocation" : mismatch) << '\n';
        return false;
    }
    return true;
}

struct tree_failure {
    const char *name;
    const tree::fixture &data;
    tree::limits bounds;
    tlv_result_t expected;
};

// Failing structural calls report a diagnostic without allocating.
template<class Runner, class Details>
bool check_tree_failure(const tree_failure &failure, const char *language)
{
    std::vector<uint8_t> output(failure.data.wire().size() + 1, 0xcc);
    Details details{};
    Runner runner(failure.data, output.data(), failure.bounds, &details);
    tlv_result_t initialized = TLV_END;
    tree::observation seen;
    const bool heap = allocated([&] {
        initialized = runner.reset();
        if (initialized == TLV_OK) {
            seen = runner.run();
        }
    });
    tlv_diagnostic_t reported;
    if constexpr (std::is_same_v<Details, tlv_diagnostic_t>) {
        reported = details;
    } else {
        reported = opentlv::core::to_c(details);
    }
    if (heap || initialized != TLV_OK || seen.result != failure.expected ||
        reported.result != failure.expected) {
        std::cerr << language << " structural failure '" << failure.name
                  << "' failed (heap allocation=" << heap << ", result=" << seen.result << ")\n";
        return false;
    }
    return true;
}

// Returns the number of checks, or zero after reporting a failure.
size_t check_tree_failures()
{
    const tree::fixture reader({tree::operation::tree_read, tree::shape::chain, 4});
    const tree::fixture writer({tree::operation::tree_write, tree::shape::chain, 4});
    // Declaring one byte less for the outer container puts its child beyond it.
    std::vector<uint8_t> nested = reader.wire();
    --nested[3];
    const size_t size = reader.wire().size();
    const tree_failure failures[] = {
        {"truncated root", reader, {reader.wire().data(), size - 1}, TLV_ERR_TRUNCATED},
        {"child beyond its parent", reader, {nested.data(), nested.size()}, TLV_ERR_NESTING},
        {"reader depth", reader, {nullptr, 0, 3}, TLV_ERR_DEPTH},
        {"short output", writer, {nullptr, 0, SIZE_MAX, size - 1}, TLV_ERR_BUFFER_TOO_SHORT},
        {"writer depth", writer, {nullptr, 0, 3}, TLV_ERR_DEPTH},
    };
    for (const auto &failure : failures) {
        if (!check_tree_failure<tree::c_runner, tlv_diagnostic_t>(failure, "c99") ||
            !check_tree_failure<tree::cpp_runner, opentlv::core::diagnostic>(failure, "cpp17")) {
            return 0;
        }
    }
    return 2 * (sizeof failures / sizeof failures[0]);
}

// A caller's allocator over a static arena. It never calls the C or C++
// allocators, so the probe observes any allocation that a Document makes
// behind its caller's allocator.
class arena {
public:
    tlv_allocator_t allocator() { return {allocate, release, this}; }
    size_t outstanding() const { return blocks_; }
    void clear() { used_ = 0; }

private:
    static void *allocate(void *context, size_t size) noexcept
    {
        auto &self = *static_cast<arena *>(context);
        constexpr size_t alignment = alignof(std::max_align_t);
        const size_t start = (self.used_ + alignment - 1) / alignment * alignment;
        if (start > sizeof self.bytes_ || size > sizeof self.bytes_ - start) {
            return nullptr;
        }
        self.used_ = start + size;
        ++self.blocks_;
        return self.bytes_ + start;
    }

    static void release(void *context, void *, size_t) noexcept
    {
        --static_cast<arena *>(context)->blocks_;
    }

    alignas(std::max_align_t) unsigned char bytes_[size_t{1} << 20];
    size_t used_ = 0;
    size_t blocks_ = 0;
};

// Read every Document workload with the default allocator, and run every
// workload through the arena from creation to destruction. Returns the
// number of checks, or zero after reporting a failure.
size_t check_documents()
{
    static arena storage;
    const auto allocator = storage.allocator();
    size_t checks = 0;
    for (const auto &entry : doc::workloads()) {
        const doc::fixture data(entry);
        const auto id = "c99/" + entry.id();
        if (entry.op == doc::operation::walk || entry.op == doc::operation::find ||
            entry.op == doc::operation::encode) {
            doc::runner reader(data);
            const auto prepared = reader.reset();
            doc::observation seen;
            const bool heap = allocated([&] { seen = reader.run(); });
            const auto mismatch = prepared == TLV_OK ? data.validate(reader.document(), seen)
                                                     : std::string("document preparation");
            if (heap || !mismatch.empty()) {
                std::cerr << id << " read failed: " << (heap ? "heap allocation" : mismatch)
                          << '\n';
                return 0;
            }
            ++checks;
        }
        storage.clear();
        doc::runner editor(data, &allocator);
        tlv_result_t prepared = TLV_END;
        doc::observation seen;
        const bool heap = allocated([&] {
            prepared = editor.reset();
            if (prepared == TLV_OK) {
                seen = editor.run();
            }
        });
        const auto mismatch = prepared == TLV_OK ? data.validate(editor.document(), seen)
                                                 : std::string("document preparation");
        const bool released = !allocated([&] { editor.destroy(); });
        if (heap || !released || storage.outstanding() != 0 || !mismatch.empty()) {
            std::cerr << id << " with a caller's allocator failed: "
                      << (heap || !released  ? "heap allocation"
                          : mismatch.empty() ? "outstanding blocks"
                                             : mismatch)
                      << '\n';
            return 0;
        }
        ++checks;
    }
    return checks;
}
} // namespace

int main()
{
    bool controls = false;
    try {
        controls = check_controls();
    } catch (const std::bad_alloc &) {
        // The owners have released the earlier control blocks.
        opentlv_allocation_active = 0;
        std::cerr << "Allocation controls failed: operator new could not allocate memory\n";
    }
    if (!controls || !check_core_views()) {
        return EXIT_FAILURE;
    }
    const auto cases = workloads();
    if (cases.size() != 1792) {
        std::cerr << "Expected 1792 v1 workloads, found " << cases.size() << '\n';
        return EXIT_FAILURE;
    }
    for (const auto &entry : cases) {
        const fixture data(entry);
        if (!check<c_timing>(entry, data, "c99") || !check<cpp_timing>(entry, data, "cpp17")) {
            return EXIT_FAILURE;
        }
    }
    const auto structural = tree::workloads();
    for (const auto &entry : structural) {
        const tree::fixture data(entry);
        if (!check_tree<tree::c_runner>(data, "c99") ||
            !check_tree<tree::cpp_runner>(data, "cpp17")) {
            return EXIT_FAILURE;
        }
    }
    const size_t failures = check_tree_failures();
    if (failures == 0) {
        return EXIT_FAILURE;
    }
    const size_t documents = check_documents();
    if (documents == 0) {
        return EXIT_FAILURE;
    }
    std::cout << "Zero observed heap allocations in Core result/value checks, " << 2 * cases.size()
              << " C99 and C++17 workloads, " << 2 * structural.size() << " structural workloads, "
              << failures << " structural failures and " << documents
              << " Document checks. All allocation controls passed.\n";
    return EXIT_SUCCESS;
}
