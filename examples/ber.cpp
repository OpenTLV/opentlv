// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.hpp>
#include <opentlv/io/format_io.hpp>
#include <algorithm>
#include <iterator>

int main()
{
    using namespace opentlv;
    constexpr std::uint8_t wire[]{0x30, 0x80, 0x30, 0x02, 0x05, 0x00, 0x00, 0x00};
    std::uint8_t output[sizeof wire]{};
    format ber;
    format_tree_reader reader;
    format_tree_writer writer;
    read_frame input_frames[2];
    write_frame output_frames[2];
    if (ber::init(ber) != result::ok ||
        reader.init(ber, {wire, sizeof wire}, input_frames, 2) != result::ok ||
        writer.init(ber, {output, sizeof output}, output_frames, 2) != result::ok) {
        return 1;
    }
    event item;
    result code;
    while ((code = reader.next(item)) == result::ok) {
        if (item.kind == event_kind::begin) {
            const auto framing = reader.observation().form;
            // The definite inner container contains one shortest-form NULL (05 00).
            const auto budget =
                framing == form::definite ? std::optional<logical_size>{2} : std::nullopt;
            code = writer.write(item, framing, budget);
        } else {
            code = writer.write(item);
        }
        if (code != result::ok) {
            return 1;
        }
    }
    return code != result::end || writer.finish() != result::ok ||
           !std::equal(std::begin(output), std::end(output), wire);
}
