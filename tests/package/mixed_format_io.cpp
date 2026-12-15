// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/io/format_io.hpp>

#include <cstdio>
#include <typeinfo>

struct cursor_functions {
#define OPENTLV_ABI_FUNCTION(result, name, args) result(*address_##name) args;
#include "../abi/format-io-functions.inc"
#undef OPENTLV_ABI_FUNCTION
};

cursor_functions header_cursor_functions();
const std::type_info &header_reader_type();

#ifdef OPENTLV_LINKED_FORMAT_IO
int main()
{
    if (header_reader_type() == typeid(opentlv::format_reader)) {
        std::fputs("C++ cursor types share an identity\n", stderr);
        return 1;
    }
    const auto header = header_cursor_functions();
#define OPENTLV_ABI_FUNCTION(result, name, args)                                                   \
    if (header.address_##name == &name) {                                                          \
        std::fputs(#name " resolves to the same address in both modes\n", stderr);                 \
        return 1;                                                                                  \
    }
#include "../abi/format-io-functions.inc"
#undef OPENTLV_ABI_FUNCTION
    opentlv_format_reader_t reader{};
    const opentlv_fixed_format_t fixed = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    opentlv_format_t format{};
    opentlv_decoded_t item{};
    return opentlv_format_init_fixed(&format, &fixed) != OPENTLV_OK ||
           header.address_opentlv_format_reader_init(&reader, nullptr, 0, &format) != OPENTLV_OK ||
           opentlv_format_reader_next(&reader, &item, nullptr) != OPENTLV_END;
}
#else
const std::type_info &header_reader_type()
{
    return typeid(opentlv::format_reader);
}

cursor_functions header_cursor_functions()
{
    return {
#define OPENTLV_ABI_FUNCTION(result, name, args) &name,
#include "../abi/format-io-functions.inc"
#undef OPENTLV_ABI_FUNCTION
    };
}
#endif
