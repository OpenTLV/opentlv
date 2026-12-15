#include <opentlv/document/document.hpp>

#include <cstdlib>
#include <cstring>

int main()
{
    const auto primitive = [](opentlv::tag_view, opentlv::kind &kind) noexcept {
        kind = opentlv::kind::primitive;
        return opentlv::result::ok;
    };
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    const opentlv_document_options_t options{
        opentlv::to_c(format), opentlv::to_c(opentlv::classifier{primitive}), nullptr, 0, 1, 3, 0};
    const std::uint8_t input[] = {1, 1, 0xab};
    opentlv::document document;
    if (opentlv::document::parse(options, {input, sizeof input}, {}, document) !=
        opentlv::result::ok)
        return EXIT_FAILURE;

    std::uint8_t output[sizeof input]{};
    std::size_t written = 0;
    if (document.encode({}, format, {output, sizeof output}, {}, written) != opentlv::result::ok ||
        written != sizeof input || std::memcmp(output, input, written) != 0)
        return EXIT_FAILURE;
    opentlv::format home;
    if (home.init(format) != opentlv::result::ok)
        return EXIT_FAILURE;
    const opentlv_document_format_options_t generic{
        home.native(), options.classifier, nullptr, 0, 1, 3, 0};
    if (opentlv::document::create_format(generic, document) != opentlv::result::ok ||
        opentlv::document::create({}, document) != opentlv::result::null_arg || !document)
        return EXIT_FAILURE;
    if (opentlv::document::parse(generic, {input, sizeof input}, nullptr, 0, document) !=
            opentlv::result::ok ||
        document.encode({}, &home, {output, sizeof output}, nullptr, written) !=
            opentlv::result::ok ||
        written != sizeof input || std::memcmp(output, input, written) != 0)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
