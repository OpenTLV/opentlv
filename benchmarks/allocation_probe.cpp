// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "document.hpp"
#include "fixtures.hpp"
#include "structure.hpp"
#include "timing.hpp"
#include <opentlv/core/formats/ber.hpp>
#include <opentlv/document/document.hpp>
#include <opentlv/io/format_io.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <iterator>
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

template<std::size_t N, typename Init>
bool check_format_round_trip(const std::uint8_t (&input)[N], std::size_t prefix, Init initialize)
{
    std::uint8_t output[N]{};
    opentlv::format format;
    opentlv::decoded decoded;
    opentlv::measurement sizes{};
    std::size_t written = 0;
    bool valid = false;
    const bool heap = allocated([&] {
        valid = initialize(format) == opentlv::result::ok &&
                format.decode({input, N}, decoded) == opentlv::result::ok &&
                format.measure(decoded.element.tag, decoded.element.value.size, sizes) ==
                    opentlv::result::ok &&
                format.encode(decoded.element, {output, N}, written) == opentlv::result::ok;
    });
    if (heap || !valid || sizes.prefix != prefix || written != N ||
        !std::equal(std::begin(input), std::end(input), output)) {
        std::cerr << "Generic format failed its allocation or round-trip check\n";
        return false;
    }
    return true;
}

bool check_generic_format()
{
    const std::uint8_t fixed[] = {0, 0x85, 1, 0xaa};
    const std::uint8_t ber[5 + 128] = {0xdf, 0x81, 0, 0x81, 0x80};
    return check_format_round_trip(fixed, 3,
                                   [](opentlv::format &f) {
                                       return f.init({{2}, {1, opentlv::byte_order::big_endian}});
                                   }) &&
           check_format_round_trip(ber, 5,
                                   [](opentlv::format &f) { return opentlv::ber::init(f); });
}

bool check_generic_document()
{
    const std::uint8_t input[] = {0x20, 2, 1, 0};
    const std::uint8_t expected[] = {0x20, 0, 3, 1, 0, 0};
    auto classify = [](opentlv::tag_view tag, opentlv::kind &kind) noexcept {
        kind = tag.data[0] == 0x20 ? opentlv::kind::constructed : opentlv::kind::primitive;
        return opentlv::result::ok;
    };
    opentlv::format home, dest;
    if (home.init({{1}, {1, opentlv::byte_order::big_endian}}) != opentlv::result::ok ||
        dest.init({{1}, {2, opentlv::byte_order::big_endian}}) != opentlv::result::ok) {
        return false;
    }
    const opentlv_document_format_options_t options{home.native(),
                                                    opentlv::to_c(opentlv::classifier{classify}),
                                                    nullptr,
                                                    1,
                                                    2,
                                                    sizeof input,
                                                    0};
    opentlv_read_frame_t reader{};
    opentlv::document document;
    if (opentlv::document::parse(options, {input, sizeof input}, &reader, 1, document) !=
        opentlv::result::ok) {
        return false;
    }
    opentlv_document_measure_frame_t sum{};
    opentlv_write_frame_t writer{};
    size_t saved = 0, measured = 0, written = 0;
    opentlv_document_requirements_t counts{};
    opentlv_document_workspace_t work{&sum, 1, &saved, 1, &writer, 1};
    std::uint8_t output[sizeof expected]{};
    bool valid = false;
    const bool heap = allocated([&] {
        valid = document.requirements({}, &dest, counts) == opentlv::result::ok &&
                document.measure({}, &dest, &work, measured) == opentlv::result::ok &&
                document.encode({}, &dest, {output, sizeof output}, &work, written) ==
                    opentlv::result::ok;
    });
    if (heap || !valid || measured != sizeof expected || written != measured ||
        !std::equal(std::begin(output), std::end(output), expected)) {
        std::cerr << "Generic Document destination planning or allocation check failed\n";
        return false;
    }
    return true;
}

bool check_generic_io()
{
    const std::uint8_t input[] = {0x20, 2, 1, 0};
    std::uint8_t output[sizeof input]{};
    auto classify = [](opentlv::tag_view tag, opentlv::kind &kind) noexcept {
        kind = tag.data[0] == 0x20 ? opentlv::kind::constructed : opentlv::kind::primitive;
        return opentlv::result::ok;
    };
    const opentlv::classifier policy(classify);
    opentlv::format settings;
    opentlv::read_frame read_frame{};
    opentlv::write_frame write_frame{};
    opentlv::format_tree_reader reader;
    opentlv::format_tree_writer writer;
    opentlv::format_reader flat;
    opentlv::format_writer sink;
    opentlv::event item;
    opentlv::decoded decoded;
    constexpr auto ok = opentlv::result::ok;
    bool valid = false;
    const bool heap = allocated([&] {
        valid = settings.init({{1}, {1, opentlv::byte_order::big_endian}}) == ok &&
                flat.init(settings, {input, sizeof input}) == ok && flat.next(decoded) == ok &&
                sink.init(settings, {output, sizeof output}) == ok &&
                sink.write(decoded.element) == ok &&
                reader.init(settings, {input, sizeof input}, &read_frame, 1, &policy) == ok &&
                writer.init(settings, {output, sizeof output}, &write_frame, 1, &policy) == ok &&
                reader.next(item) == ok && writer.write(item, item.element.value.size) == ok &&
                reader.next(item) == ok && writer.write(item) == ok && reader.next(item) == ok &&
                writer.write(item) == ok && writer.finish() == ok;
    });
    return valid && !heap && writer.position() == sizeof input &&
           std::equal(std::begin(input), std::end(input), std::begin(output), std::end(output));
}

bool check_core_views()
{
    const uint8_t byte = 0xaa;
    for (bool valid : {true, false}) {
        const uint8_t *data = valid ? &byte : nullptr;
        const auto expected = valid ? OPENTLV_OK : OPENTLV_ERR_NULL_ARG;
        const auto category =
            valid ? OPENTLV_RESULT_CATEGORY_SUCCESS : OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT;
        opentlv_value_t native{};
        opentlv::value_view typed{};
        opentlv_result_category_t c_category;
        opentlv::result_category cpp_category;
        opentlv_result_t c_result;
        opentlv::result cpp_result;
        const bool heap = allocated([&] {
            c_category = opentlv_result_category(expected);
            cpp_category = opentlv::category(opentlv::from_c(expected));
            c_result = opentlv_value_init(data, 1, &native);
            cpp_result = opentlv::make_value_view(data, 1, typed);
        });
        if (heap || c_category != category || opentlv::to_c(cpp_category) != category ||
            c_result != expected || opentlv::to_c(cpp_result) != expected || native.data != data ||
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
    opentlv_result_t initialized;
    opentlv_result_t result = OPENTLV_END;
    const bool heap = allocated([&] {
        initialized = adapter.reset_cursor();
        if (initialized == OPENTLV_OK) {
            result = adapter.run();
        }
    });
    if (initialized != OPENTLV_OK) {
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
    opentlv_result_t initialized = OPENTLV_END;
    tree::observation seen;
    const bool heap = allocated([&] {
        initialized = runner.reset();
        if (initialized == OPENTLV_OK) {
            seen = runner.run();
        }
    });
    const auto mismatch = initialized == OPENTLV_OK ? data.validate(seen, {}, output)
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
    opentlv_result_t expected;
};

// Failing structural calls report a diagnostic without allocating.
template<class Runner, class Details>
bool check_tree_failure(const tree_failure &failure, const char *language)
{
    std::vector<uint8_t> output(failure.data.wire().size() + 1, 0xcc);
    Details details{};
    Runner runner(failure.data, output.data(), failure.bounds, &details);
    opentlv_result_t initialized = OPENTLV_END;
    tree::observation seen;
    const bool heap = allocated([&] {
        initialized = runner.reset();
        if (initialized == OPENTLV_OK) {
            seen = runner.run();
        }
    });
    opentlv_diagnostic_t reported;
    if constexpr (std::is_same_v<Details, opentlv_diagnostic_t>) {
        reported = details;
    } else {
        reported = opentlv::to_c(details);
    }
    if (heap || initialized != OPENTLV_OK || seen.result != failure.expected ||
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
        {"truncated root", reader, {reader.wire().data(), size - 1}, OPENTLV_ERR_TRUNCATED},
        {"child beyond its parent", reader, {nested.data(), nested.size()}, OPENTLV_ERR_NESTING},
        {"reader depth", reader, {nullptr, 0, 3}, OPENTLV_ERR_DEPTH},
        {"short output", writer, {nullptr, 0, SIZE_MAX, size - 1}, OPENTLV_ERR_BUFFER_TOO_SHORT},
        {"writer depth", writer, {nullptr, 0, 3}, OPENTLV_ERR_DEPTH},
    };
    for (const auto &failure : failures) {
        if (!check_tree_failure<tree::c_runner, opentlv_diagnostic_t>(failure, "c99") ||
            !check_tree_failure<tree::cpp_runner, opentlv::diagnostic>(failure, "cpp17")) {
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
    opentlv_allocator_t allocator() { return {allocate, release, this}; }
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
        if (doc::read_only(entry.op)) {
            doc::runner reader(data);
            const auto prepared = reader.reset();
            doc::observation seen;
            const bool heap = allocated([&] { seen = reader.run(); });
            const auto mismatch = prepared == OPENTLV_OK ? data.validate(reader.document(), seen)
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
        opentlv_result_t prepared = OPENTLV_END;
        doc::observation seen;
        const bool heap = allocated([&] {
            prepared = editor.reset();
            if (prepared == OPENTLV_OK) {
                seen = editor.run();
            }
        });
        const auto mismatch = prepared == OPENTLV_OK ? data.validate(editor.document(), seen)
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
    if (!controls || !check_core_views() || !check_generic_format() || !check_generic_io() ||
        !check_generic_document()) {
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
    std::cout << "Zero observed heap allocations in Core result/value and generic format checks, "
              << 2 * cases.size() << " C99 and C++17 workloads, " << 2 * structural.size()
              << " structural workloads, " << failures << " structural failures and " << documents
              << " Document checks. All allocation controls passed.\n";
    return EXIT_SUCCESS;
}
