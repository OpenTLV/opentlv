// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "document.hpp"

#include <benchmark/benchmark.h>

#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <string_view>

namespace {

using namespace opentlv_bench::document;

// Match the structural runner: prepare 32 documents outside the timed interval.
constexpr size_t batch_size = 32;

// Run once with a fresh document and compare the result and the tree.
std::string preflight(const fixture &data)
{
    runner prepared(data);
    if (prepared.reset() != OPENTLV_OK) {
        return "document preparation";
    }
    const auto seen = prepared.run();
    return data.validate(prepared.document(), seen);
}

void measure(benchmark::State &state, const workload &entry, bool &failed)
{
    const fixture data(entry);
    const auto mismatch = preflight(data);
    if (!mismatch.empty()) {
        state.SkipWithError("fixture check failed: " + mismatch);
        failed = true;
        return;
    }

    std::array<std::unique_ptr<runner>, batch_size> runners;
    std::array<observation, batch_size> seen;
    for (auto &prepared : runners) {
        prepared = std::make_unique<runner>(data);
    }
    while (state.KeepRunningBatch(batch_size)) {
        state.PauseTiming();
        for (auto &prepared : runners) {
            if (prepared->reset() != OPENTLV_OK) {
                state.SkipWithError("document preparation failed");
                failed = true;
                return;
            }
        }
        state.ResumeTiming();
        for (size_t i = 0; i < batch_size; ++i) {
            seen[i] = runners[i]->run();
            benchmark::DoNotOptimize(seen[i]);
            benchmark::ClobberMemory();
        }
    }

    for (size_t i = 0; i < batch_size; ++i) {
        const auto failure = data.validate(runners[i]->document(), seen[i]);
        if (!failure.empty()) {
            state.SkipWithError("timed output failed: " + failure);
            failed = true;
            return;
        }
    }
    const auto nodes = static_cast<double>(data.nodes());
    state.counters["nodes_per_operation"] = static_cast<double>(data.processed());
    state.counters["wire_bytes"] = static_cast<double>(data.stream().wire().size());
    // Storage that the built document requested from its allocator.
    state.counters["document_bytes"] = static_cast<double>(data.document_bytes());
    state.counters["document_blocks"] = static_cast<double>(data.document_blocks());
    state.counters["empty_document_bytes"] = static_cast<double>(data.empty_bytes());
    state.counters["bytes_per_node"] =
        static_cast<double>(data.document_bytes() - data.empty_bytes()) / nodes;
    // items_per_second counts nodes, so 1e9 / items_per_second is ns per node.
    state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.processed()));
}

// Validate every workload and print the sorted IDs.
int list()
{
    std::set<std::string> ids;
    for (const auto &entry : workloads()) {
        const fixture data(entry);
        const auto mismatch = preflight(data);
        const auto id = "c99/" + entry.id();
        if (!mismatch.empty() || !ids.insert(id).second) {
            std::cerr << id << " failed: " << (mismatch.empty() ? "duplicate" : mismatch) << '\n';
            return EXIT_FAILURE;
        }
    }
    for (const auto &id : ids) {
        std::cout << id << '\n';
    }
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--list") {
        return list();
    }
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) {
        return EXIT_FAILURE;
    }
    bool failed = false;
    for (const auto &entry : workloads()) {
        benchmark::RegisterBenchmark(
            "c99/" + entry.id(),
            [entry, &failed](benchmark::State &state) { measure(state, entry, failed); })
            ->Unit(benchmark::kNanosecond)
            ->UseRealTime();
    }
    const auto matched = benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return matched && !failed ? EXIT_SUCCESS : EXIT_FAILURE;
}
