// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "document.hpp"

#include <valgrind/callgrind.h>

#include <cstdlib>
#include <iostream>
#include <string_view>

namespace {

using namespace opentlv_bench;

template<class Runner> auto profile(Runner &prepared)
{
    CALLGRIND_TOGGLE_COLLECT;
    const auto seen = prepared.run();
    CALLGRIND_TOGGLE_COLLECT;
    return seen;
}

std::string measure(const document::workload &entry)
{
    const document::fixture data(entry);
    document::runner prepared(data);
    if (prepared.reset() != OPENTLV_OK) {
        return "document preparation";
    }
    const auto seen = profile(prepared);
    return data.validate(prepared.document(), seen);
}

std::string measure(const tree::workload &entry)
{
    const tree::fixture data(entry);
    std::vector<uint8_t> output(data.wire().size() + 1, 0xcc);
    tree::c_runner prepared(data, output.data());
    if (prepared.reset() != OPENTLV_OK) {
        return "cursor preparation";
    }
    const auto seen = profile(prepared);
    return data.validate(seen, {}, output);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2 || !RUNNING_ON_VALGRIND) {
        std::cerr << "Run under Callgrind with --collect-atstart=no and one C99 workload ID.\n";
        return EXIT_FAILURE;
    }
    const std::string_view id(argv[1]);
    std::string error = "unknown workload";
    for (const auto &entry : document::workloads()) {
        if (id == "document/c99/" + entry.id()) {
            error = measure(entry);
            break;
        }
    }
    for (const auto &entry : tree::workloads()) {
        if (id == "structure/c99/" + entry.id()) {
            error = measure(entry);
            break;
        }
    }
    if (!error.empty()) {
        std::cerr << id << ": " << error << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
