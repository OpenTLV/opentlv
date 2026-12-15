#ifdef _WIN32
// Compile the OpenTLV headers after the Windows platform macros, including
// min and max, which consumers get unless they define NOMINMAX.
#include <windows.h>
#endif
#include <opentlv/io/reader/reader.hpp>
#include <opentlv/io/writer/writer.hpp>
#include <opentlv/tlv.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#if __cplusplus != 201703L && (!defined(_MSVC_LANG) || _MSVC_LANG != 201703L)
#error "Expected the OpenTLV target to select C++17"
#endif

int main()
{
    const std::uint8_t tag[] = {0xa5};
    opentlv::element_view element{{tag, sizeof tag}, {}};
    const opentlv::fixed_format format{{1}, {2, opentlv::byte_order::big_endian}};
    const std::uint8_t payload[] = {0xab};
    const std::uint8_t expected[] = {0xa5, 0x00, 0x01, 0xab};
    std::uint8_t wire[sizeof expected]{};
    opentlv::writer writer;
    if (opentlv::make_value_view(payload, sizeof payload, element.value) != opentlv::result::ok)
        return EXIT_FAILURE;
    if (writer.init(format, {wire, sizeof wire}) != opentlv::result::ok ||
        writer.write(element) != opentlv::result::ok || writer.position() != sizeof expected ||
        std::memcmp(wire, expected, sizeof expected) != 0)
        return EXIT_FAILURE;

    opentlv::reader reader;
    opentlv::element_view decoded{};
    if (reader.init(format, {wire, writer.position()}) != opentlv::result::ok ||
        reader.next(decoded) != opentlv::result::ok)
        return EXIT_FAILURE;
    if (decoded.tag.data != wire || decoded.value.size != 1 || decoded.value.data[0] != payload[0])
        return EXIT_FAILURE;

    opentlv::diagnostic diagnostic{};
    if (reader.next(decoded, &diagnostic) != opentlv::result::end ||
        diagnostic.result != opentlv::result::end ||
        diagnostic.field != opentlv::diagnostic_field::none ||
        opentlv::category(diagnostic.result) != opentlv::result_category::end ||
        std::strcmp(opentlv::result_string(diagnostic.result), "end of input") != 0)
        return EXIT_FAILURE;
    opentlv::format descriptor;
    opentlv::format_reader generic_reader;
    opentlv::format_writer generic_writer;
    opentlv::decoded item;
    if (descriptor.init(format) != opentlv::result::ok ||
        generic_reader.init(descriptor, {expected, sizeof expected}) != opentlv::result::ok ||
        generic_writer.init(descriptor, {wire, sizeof wire}) != opentlv::result::ok ||
        generic_reader.next(item) != opentlv::result::ok ||
        generic_writer.write(item.element) != opentlv::result::ok ||
        std::memcmp(wire, expected, sizeof expected))
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
