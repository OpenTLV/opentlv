// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/tlv.hpp>

#include <array>
#include <cstdlib>

extern "C" {
decltype(opentlv_result_category) c_category;
decltype(opentlv_value_init) c_value;
decltype(opentlv_fixed_format_element_size) c_measure;
decltype(opentlv_element_read) c_read;
decltype(opentlv_reader_next) c_next;
decltype(opentlv_element_write) c_write;
decltype(opentlv_writer_write) c_append;

// Retain the caller in the binary, with runtime arguments and inlined wrappers.
[[gnu::noipa]] opentlv::result_category cpp_category(opentlv::result code)
{
    return opentlv::category(code);
}

[[gnu::noipa]] opentlv::result cpp_value(const uint8_t *data, opentlv_size_t size,
                                         opentlv::value_view &out)
{
    return opentlv::make_value_view(data, size, out);
}

[[gnu::noipa]] opentlv::result cpp_measure(const opentlv::fixed_format &format,
                                           const opentlv::element_view &source, size_t &size)
{
    return opentlv::element_size(format, source, size);
}

[[gnu::noipa]] opentlv::result cpp_read(const uint8_t *data, size_t size,
                                        const opentlv::fixed_format &format,
                                        opentlv::element_view &out, size_t &count)
{
    return opentlv::read(format, {data, size}, out, count);
}

[[gnu::noipa]] opentlv::result cpp_next(opentlv::reader &cursor, opentlv::element_view &out)
{
    return cursor.next(out);
}

[[gnu::noipa]] opentlv::result cpp_write(uint8_t *data, size_t capacity,
                                         const opentlv::fixed_format &format,
                                         const opentlv::element_view &source, size_t &count)
{
    return opentlv::write(format, {data, capacity}, source, count);
}

[[gnu::noipa]] opentlv::result cpp_append(opentlv::writer &cursor,
                                          const opentlv::element_view &source)
{
    return cursor.write(source);
}
}

namespace {

constexpr std::array<uint8_t, 7> wire{0x12, 0x34, 0x00, 0x03, 0xaa, 0xbb, 0xcc};
constexpr opentlv::fixed_format format{{2}, {2, opentlv::byte_order::big_endian}};
constexpr opentlv::element_view source{{wire.data(), 2}, {wire.data() + 4, 3}};
constexpr auto native_format = opentlv::to_c(format);
constexpr auto native_source = opentlv::to_c(source);

template<typename Element>
bool matches(const Element &element, const opentlv::element_view &expected)
{
    return element.tag.data == expected.tag.data && element.tag.size == expected.tag.size &&
           element.value.data == expected.value.data && element.value.size == expected.value.size;
}

bool check_values(bool valid)
{
    const uint8_t *data = valid ? wire.data() : nullptr;
    const auto code = valid ? OPENTLV_OK : OPENTLV_ERR_NULL_ARG;
    const auto category =
        valid ? OPENTLV_RESULT_CATEGORY_SUCCESS : OPENTLV_RESULT_CATEGORY_INVALID_ARGUMENT;
    opentlv_value_t native = native_source.value;
    opentlv::value_view typed = source.value;
    const auto expected = valid ? opentlv::value_view{data, wire.size()} : source.value;
    return c_category(code) == category &&
           opentlv::to_c(cpp_category(opentlv::from_c(code))) == category &&
           c_value(data, wire.size(), &native) == code &&
           opentlv::to_c(cpp_value(data, wire.size(), typed)) == code &&
           native.data == expected.data && native.size == expected.size &&
           typed.data == expected.data && typed.size == expected.size;
}

bool check_record(size_t size)
{
    const bool complete = size == wire.size();
    const auto read_code = complete ? OPENTLV_OK : OPENTLV_ERR_TRUNCATED;
    const auto write_code = complete ? OPENTLV_OK : OPENTLV_ERR_BUFFER_TOO_SHORT;
    // Distinct nonempty sentinels expose partial updates on a short read.
    constexpr opentlv::element_view sentinel{{wire.data() + 1, 1}, {wire.data() + 2, 2}};
    const auto &expected = complete ? source : sentinel;
    auto native = opentlv::to_c(sentinel);
    auto typed = sentinel;
    size_t c_count = 42, cpp_count = 42;
    if (c_read(wire.data(), size, &native_format, &native, &c_count) != read_code ||
        opentlv::to_c(cpp_read(wire.data(), size, format, typed, cpp_count)) != read_code ||
        c_count != (complete ? wire.size() : 42) || cpp_count != c_count ||
        !matches(native, expected) || !matches(typed, expected)) {
        return false;
    }

    opentlv_reader_t c_reader;
    opentlv::reader cpp_reader;
    native = opentlv::to_c(sentinel);
    typed = sentinel;
    if (opentlv_reader_init(&c_reader, wire.data(), size, &native_format) != OPENTLV_OK ||
        cpp_reader.init(format, {wire.data(), size}) != opentlv::result::ok ||
        c_next(&c_reader, &native) != read_code ||
        opentlv::to_c(cpp_next(cpp_reader, typed)) != read_code ||
        c_reader.pos != (complete ? size : 0) || cpp_reader.position() != c_reader.pos ||
        !matches(native, expected) || !matches(typed, expected)) {
        return false;
    }

    std::array<uint8_t, wire.size()> c_output{}, cpp_output{};
    const auto expected_output = complete ? wire : c_output;
    c_count = cpp_count = 42;
    if (c_write(c_output.data(), size, &native_format, &native_source, &c_count) != write_code ||
        opentlv::to_c(cpp_write(cpp_output.data(), size, format, source, cpp_count)) !=
            write_code ||
        c_count != wire.size() || cpp_count != c_count || c_output != expected_output ||
        cpp_output != c_output) {
        return false;
    }

    opentlv_writer_t c_writer;
    opentlv::writer cpp_writer;
    c_output.fill(0);
    cpp_output.fill(0);
    return opentlv_writer_init(&c_writer, c_output.data(), size, &native_format) == OPENTLV_OK &&
           cpp_writer.init(format, {cpp_output.data(), size}) == opentlv::result::ok &&
           c_append(&c_writer, &native_source) == write_code &&
           opentlv::to_c(cpp_append(cpp_writer, source)) == write_code &&
           c_writer.pos == (complete ? size : 0) && cpp_writer.position() == c_writer.pos &&
           c_output == expected_output && cpp_output == c_output;
}

} // namespace

int main()
{
    size_t c_size = 0, cpp_size = 0;
    return check_values(true) && check_values(false) &&
                   c_measure(&native_format, &native_source, &c_size) == OPENTLV_OK &&
                   cpp_measure(format, source, cpp_size) == opentlv::result::ok &&
                   c_size == wire.size() && cpp_size == c_size && check_record(wire.size()) &&
                   check_record(3)
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}
