// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/io/format_io.hpp>
#include <algorithm>
#include <iterator>

int main()
{
    using namespace opentlv;
    constexpr std::uint8_t unbind[]{0x30, 0x05, 0x02, 0x01, 0x01, 0x42, 0x00};
    std::uint8_t output[sizeof unbind]{};
    format ber;
    format_tree_reader reader;
    format_tree_writer writer;
    read_frame input_frame;
    write_frame output_frame;
    if (ber.init_ber() != result::ok ||
        reader.init(ber, {unbind, sizeof unbind}, &input_frame, 1) != result::ok ||
        writer.init(ber, {output, sizeof output}, &output_frame, 1) != result::ok) {
        return 1;
    }
    event item;
    result code;
    while ((code = reader.next(item)) == result::ok) {
        std::optional<logical_size> content_size;
        if (item.kind == event_kind::begin) {
            content_size = item.element.value.size;
        }
        if (writer.write(item, content_size) != result::ok) {
            return 1;
        }
    }
    return code != result::end || writer.finish() != result::ok ||
           !std::equal(std::begin(output), std::end(output), unbind);
}
