// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/document/document.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

int main()
{
    const auto primitive = [](opentlv::tag_view, opentlv::kind &kind) noexcept {
        kind = opentlv::kind::primitive;
        return opentlv::result::ok;
    };
    const std::uint8_t input[] = {0x01, 1, 0xAA, 0x01, 1, 0xBB, 0x02, 0};
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    const opentlv::classifier classifier{primitive};
    const opentlv_document_options_t options{
        opentlv::to_c(format), opentlv::to_c(classifier), nullptr, 0, 3, sizeof input, 0};
    // The RAII owner releases the tree before the classifier goes out of scope.
    opentlv::document document;
    auto result = opentlv::document::parse(options, {input, sizeof input}, {}, document);
    opentlv::document_node first, second;
    if (result == opentlv::result::ok) {
        result = document.first_child({}, first);
    }
    if (result == opentlv::result::ok && first) {
        result = document.next_sibling(first, second);
    }
    if (result == opentlv::result::ok && second) {
        opentlv::element_view old;
        result = document.element(second, old);
        if (result == opentlv::result::ok) {
            const std::uint8_t value = 0xCC;
            // replace copies the borrowed tag before invalidating second and old.
            result = document.replace(second, {old.tag, {&value, 1}});
        }
    }

    std::uint8_t output[sizeof input]{};
    std::size_t written = 0;
    if (result == opentlv::result::ok) {
        result = document.encode({}, format, {output, sizeof output}, {}, written);
    }
    if (result != opentlv::result::ok) {
        std::fprintf(stderr, "%s\n", opentlv::result_string(result));
        return EXIT_FAILURE;
    }
    for (std::size_t i = 0; i < written; ++i) {
        std::printf("%s%02X", i == 0 ? "" : " ", static_cast<unsigned>(output[i]));
    }
    std::putchar('\n');
    return EXIT_SUCCESS;
}
