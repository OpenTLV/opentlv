// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/tlv.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace core = opentlv::core;
namespace io = opentlv::io;

static void print_event(const core::event &event, bool first)
{
    static const char *const names[] = {"", "begin", "element", "end"};
    std::printf("%s%s %02X", first ? "" : ", ", names[static_cast<int>(event.kind)],
                static_cast<unsigned>(event.element.tag.data[0]));
    if (event.kind == core::event_kind::element) {
        for (core::logical_size i = 0; i < event.element.value.size; ++i) {
            std::printf(" %02X", static_cast<unsigned>(event.element.value.data[i]));
        }
    }
}

int main()
{
    // Tag 20 is constructed. Every other tag is primitive.
    const auto policy = [](core::tag_view tag, core::kind &role) noexcept {
        role = tag.data[0] == 0x20 ? core::kind::constructed : core::kind::primitive;
        return core::result::ok;
    };
    const core::classifier classifier{policy};
    const core::fixed_format format{{1}, {1, core::byte_order::big_endian}};
    const std::uint8_t record = 0x20, name = 0x01, flag = 0x02, value = 0xAA;
    const std::array<core::event, 4> events{{
        {core::event_kind::begin, 0, 0, {{&record, 1}, {}}},
        {core::event_kind::element, 0, 0, {{&name, 1}, {&value, 1}}},
        {core::event_kind::element, 0, 0, {{&flag, 1}, {}}},
        {core::event_kind::end, 0, 0, {}},
    }};

    // One frame is enough for a single level of nesting.
    std::array<std::uint8_t, 16> wire{};
    std::array<core::frame, 1> write_frames{}, read_frames{};
    io::tree_writer writer;
    auto result = writer.init(format, {wire.data(), wire.size()}, classifier,
                              {write_frames.data(), write_frames.size()});
    for (std::size_t i = 0; result == core::result::ok && i < events.size(); ++i) {
        result = writer.write(events[i]);
    }
    if (result == core::result::ok) {
        result = writer.finish();
    }
    if (result != core::result::ok) {
        std::fprintf(stderr, "could not write the record (%s)\n", core::result_string(result));
        return EXIT_FAILURE;
    }

    io::tree_reader reader;
    result = reader.init(format, {wire.data(), writer.position()}, classifier,
                         {read_frames.data(), read_frames.size()});
    core::event event;
    for (bool first = true;
         result == core::result::ok && (result = reader.next(event)) == core::result::ok;
         first = false) {
        print_event(event, first);
    }
    std::putchar('\n');
    if (result != core::result::end) {
        std::fprintf(stderr, "could not read the record (%s)\n", core::result_string(result));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
