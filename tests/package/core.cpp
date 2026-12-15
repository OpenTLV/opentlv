#include <opentlv/core/format.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>

int main()
{
    const std::uint8_t tag[] = {0xa5};
    const opentlv::element_view element{{tag, sizeof tag}, {}};
    const opentlv::fixed_format format{{1}, {2, opentlv::byte_order::big_endian}};
    std::size_t native;
    if (opentlv::element_size(format, element, native) != opentlv::result::ok || native != 3 ||
        opentlv::size_to_native(element.value.size, native) != opentlv::result::ok || native != 0)
        return EXIT_FAILURE;
    opentlv::format generic;
    opentlv::measurement measured{};
    if (generic.init(format) != opentlv::result::ok ||
        generic.measure(element.tag, 0, measured) != opentlv::result::ok || measured.prefix != 3)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
