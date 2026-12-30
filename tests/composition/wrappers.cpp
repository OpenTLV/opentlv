// SPDX-License-Identifier: MIT

#include <opentlv/tlv.hpp>

opentlv::result init_descriptor(opentlv::format &format) noexcept;

#ifdef TEST_FORMAT_IO
opentlv::result init_cursor(opentlv::format_reader &cursor, opentlv::byte_view input) noexcept;
extern "C" auto c_reader_next() -> decltype(&opentlv_format_reader_next);
#endif

int main()
{
    const std::uint8_t bytes[] = {4, 1, 0x7f};
    const opentlv::byte_view input{bytes, sizeof bytes};
    opentlv::format format;
    opentlv::decoded item;
    if (init_descriptor(format) != opentlv::result::ok ||
        format.decode(input, item) != opentlv::result::ok || item.element.value.size != 1 ||
        item.element.value.data != bytes + 2)
        return 1;

#ifdef TEST_IO
    const opentlv::fixed_format fixed{{1}, {1, opentlv::byte_order::big_endian}};
    opentlv::element_view element;
    std::size_t consumed = 0;
    if (opentlv::read(fixed, input, element, consumed) != opentlv::result::ok ||
        consumed != sizeof bytes || element.value.data != item.element.value.data)
        return 1;
#endif

#ifdef TEST_FORMAT_IO
    opentlv::format_reader cursor;
    if (c_reader_next() != &opentlv_format_reader_next ||
        init_cursor(cursor, input) != opentlv::result::ok ||
        cursor.next(item) != opentlv::result::ok || item.element.value.data != bytes + 2 ||
        cursor.position() != sizeof bytes || cursor.next(item) != opentlv::result::end)
        return 1;
#endif
    return 0;
}
