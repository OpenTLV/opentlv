// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "structure.hpp"

#include <benchmark/benchmark.h>

#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <string_view>

namespace {

using namespace opentlv_bench::tree;

// Match the flat runner: rewind 32 prepared cursors outside the timed interval.
constexpr size_t batch_size = 32;
constexpr uint8_t guard = 0xcc;

std::vector<uint8_t> destination(const fixture &data)
{
    return std::vector<uint8_t>(data.wire().size() + 1, guard);
}

// Run once with fresh storage and compare every published event.
template<class Runner> std::string preflight(const fixture &data)
{
    auto output = destination(data);
    Runner runner(data, output.data());
    if (runner.reset() != OPENTLV_OK) {
        return "cursor initialization";
    }
    std::vector<opentlv_event_t> published;
    const auto seen = runner.run(&published);
    return data.validate(seen, published, output);
}

template<class Runner> void measure(benchmark::State &state, const workload &entry, bool &failed)
{
    const fixture data(entry);
    const auto mismatch = preflight<Runner>(data);
    if (!mismatch.empty()) {
        state.SkipWithError("fixture check failed: " + mismatch);
        failed = true;
        return;
    }

    std::array<std::vector<uint8_t>, batch_size> outputs;
    std::array<std::unique_ptr<Runner>, batch_size> runners;
    std::array<observation, batch_size> seen;
    for (size_t i = 0; i < batch_size; ++i) {
        outputs[i] = destination(data);
        runners[i] = std::make_unique<Runner>(data, outputs[i].data());
    }
    while (state.KeepRunningBatch(batch_size)) {
        state.PauseTiming();
        for (auto &runner : runners) {
            if (runner->reset() != OPENTLV_OK) {
                state.SkipWithError("cursor initialization failed");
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
        const auto failure = data.validate(seen[i], {}, outputs[i]);
        if (!failure.empty()) {
            state.SkipWithError("timed output failed: " + failure);
            failed = true;
            return;
        }
    }
    const auto bytes = static_cast<int64_t>(data.wire().size());
    const auto events = static_cast<int64_t>(data.processed());
    state.counters["bytes_per_operation"] = static_cast<double>(bytes);
    state.counters["events_per_operation"] = static_cast<double>(events);
    state.counters["workspace_bytes"] =
        static_cast<double>(data.frames() * sizeof(opentlv_frame_t));
    state.SetBytesProcessed(state.iterations() * bytes);
    // items_per_second counts events or elements, so 1e9 / items_per_second is ns per event.
    state.SetItemsProcessed(state.iterations() * events);
}

// Validate every workload in both languages and print the sorted IDs.
int list()
{
    std::set<std::string> ids;
    for (const auto &entry : workloads()) {
        const fixture data(entry);
        for (const auto &[language, mismatch] :
             {std::pair<const char *, std::string>{"c99/", preflight<c_runner>(data)},
              std::pair<const char *, std::string>{"cpp17/", preflight<cpp_runner>(data)}}) {
            const auto id = language + entry.id();
            if (!mismatch.empty() || !ids.insert(id).second) {
                std::cerr << id << " failed: " << (mismatch.empty() ? "duplicate" : mismatch)
                          << '\n';
                return EXIT_FAILURE;
            }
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
        const auto id = entry.id();
        benchmark::RegisterBenchmark(
            "c99/" + id,
            [entry, &failed](benchmark::State &state) { measure<c_runner>(state, entry, failed); })
            ->Unit(benchmark::kNanosecond)
            ->UseRealTime();
        benchmark::RegisterBenchmark("cpp17/" + id,
                                     [entry, &failed](benchmark::State &state) {
                                         measure<cpp_runner>(state, entry, failed);
                                     })
            ->Unit(benchmark::kNanosecond)
            ->UseRealTime();
    }
    const auto matched = benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return matched && !failed ? EXIT_SUCCESS : EXIT_FAILURE;
}
