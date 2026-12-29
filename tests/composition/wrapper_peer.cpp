// SPDX-License-Identifier: MIT

#include <opentlv/tlv.hpp>

opentlv::result init_descriptor(opentlv::format &format) noexcept
{
#ifdef TEST_BER
    return opentlv::ber::init(format);
#else
    const opentlv::fixed_format fixed{{1}, {1, opentlv::byte_order::big_endian}};
    return format.init(fixed);
#endif
}

#ifdef TEST_FORMAT_IO
opentlv::result init_cursor(opentlv::linked_format_io::format_reader &cursor,
                            opentlv::byte_view input) noexcept
{
    opentlv::format format;
    const auto code = init_descriptor(format);
    return code == opentlv::result::ok ? cursor.init(format, input) : code;
}
#endif
