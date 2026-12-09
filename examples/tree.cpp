// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/tlv.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

static void print_event(const opentlv::event &event, bool first)
{
    static const char *const names[] = {"", "begin", "element", "end"};
    std::printf("%s%s %02X", first ? "" : ", ", names[static_cast<int>(event.kind)],
                static_cast<unsigned>(event.element.tag.data[0]));
    if (event.kind == opentlv::event_kind::element) {
        for (opentlv::logical_size i = 0; i < event.element.value.size; ++i) {
            std::printf(" %02X", static_cast<unsigned>(event.element.value.data[i]));
        }
    }
}

int main()
{
    // Tag 20 is constructed. Every other tag is primitive.
    const auto policy = [](opentlv::tag_view tag, opentlv::kind &role) noexcept {
        role = tag.data[0] == 0x20 ? opentlv::kind::constructed : opentlv::kind::primitive;
        return opentlv::result::ok;
    };
    const opentlv::classifier classifier{policy};
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    const std::uint8_t record = 0x20, name = 0x01, flag = 0x02, value = 0xAA;
    const std::array<opentlv::event, 4> events{{
        {opentlv::event_kind::begin, 0, 0, {{&record, 1}, {}}},
        {opentlv::event_kind::element, 0, 0, {{&name, 1}, {&value, 1}}},
        {opentlv::event_kind::element, 0, 0, {{&flag, 1}, {}}},
        {opentlv::event_kind::end, 0, 0, {}},
    }};

    // One frame is enough for a single level of nesting.
    std::array<std::uint8_t, 16> wire{};
    std::array<opentlv::frame, 1> write_frames{}, read_frames{};
    opentlv::tree_writer writer;
    auto result = writer.init(format, {wire.data(), wire.size()}, classifier,
                              {write_frames.data(), write_frames.size()});
    for (std::size_t i = 0; result == opentlv::result::ok && i < events.size(); ++i) {
        result = writer.write(events[i]);
    }
    if (result == opentlv::result::ok) {
        result = writer.finish();
    }
    if (result != opentlv::result::ok) {
        std::fprintf(stderr, "could not write the record (%s)\n", opentlv::result_string(result));
        return EXIT_FAILURE;
    }

    opentlv::tree_reader reader;
    result = reader.init(format, {wire.data(), writer.position()}, classifier,
                         {read_frames.data(), read_frames.size()});
    opentlv::event event;
    for (bool first = true;
         result == opentlv::result::ok && (result = reader.next(event)) == opentlv::result::ok;
         first = false) {
        print_event(event, first);
    }
    std::putchar('\n');
    if (result != opentlv::result::end) {
        std::fprintf(stderr, "could not read the record (%s)\n", opentlv::result_string(result));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
