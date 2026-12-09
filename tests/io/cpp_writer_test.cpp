#include <opentlv/io/writer/writer.hpp>
#include <gtest/gtest.h>
#include <array>
#include <type_traits>
#include <utility>

namespace {

static_assert(std::is_nothrow_default_constructible_v<opentlv::writer>);
static_assert(!std::is_copy_constructible_v<opentlv::writer>);
static_assert(!std::is_copy_assignable_v<opentlv::writer>);
static_assert(!std::is_move_constructible_v<opentlv::writer>);
static_assert(!std::is_move_assignable_v<opentlv::writer>);
static_assert(noexcept(opentlv::write({}, {}, {}, std::declval<std::size_t &>(), nullptr)));
static_assert(noexcept(std::declval<opentlv::writer &>().init({}, {})));
static_assert(noexcept(std::declval<opentlv::writer &>().write({}, nullptr)));
static_assert(noexcept(std::declval<const opentlv::writer &>().position()));
static_assert(noexcept(std::declval<const opentlv::writer &>().format()));

TEST(CppWriter, RejectsWritesUntilInitializationSucceeds)
{
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    const std::uint8_t tag = 0x9f;
    const opentlv::element_view valid{{&tag, 1}, {}};
    const opentlv::element_view missing_value{{&tag, 1}, {nullptr, 1}};
    opentlv::writer cursor;
    opentlv::diagnostic details{opentlv::result::truncated, opentlv::diagnostic_field::value, 7, 9,
                                3};
    EXPECT_EQ(opentlv::result::invalid_arg, cursor.write(missing_value, &details));
    EXPECT_EQ(opentlv::result::invalid_arg, details.result);
    EXPECT_EQ(opentlv::diagnostic_field::none, details.field);
    EXPECT_EQ(0u, details.offset);
    EXPECT_EQ(0u, details.required);
    EXPECT_EQ(0u, details.available);
    EXPECT_EQ(0u, cursor.position());
    ASSERT_EQ(opentlv::result::invalid_arg, cursor.init({}, {}));
    EXPECT_EQ(opentlv::result::invalid_arg, cursor.write(valid));
    EXPECT_EQ(0u, cursor.position());
    ASSERT_EQ(opentlv::result::ok, cursor.init(format, {}));
    EXPECT_EQ(opentlv::result::buffer_too_short, cursor.write(valid, &details));
    EXPECT_EQ(opentlv::diagnostic_field::element, details.field);
    EXPECT_EQ(2u, details.required);
    EXPECT_EQ(0u, details.available);
    EXPECT_EQ(0u, cursor.position());
}

TEST(CppWriter, MatchesCAndPreservesCommittedBytesOnShortAppend)
{
    opentlv::fixed_format format{{1}, {2, opentlv::byte_order::little_endian}};
    const std::uint8_t tag = 0xab;
    const std::uint8_t value[] = {0x52, 0x00};
    const opentlv::element_view element{{&tag, 1}, {value, sizeof value}};
    const auto config = opentlv::to_c(format);
    const auto source = opentlv::to_c(element);
    std::array<std::uint8_t, 6> expected{}, one_shot{}, stream{};
    expected.fill(0xcc);
    one_shot.fill(0xcc);
    stream.fill(0xcc);
    std::size_t count{}, written{};
    ASSERT_EQ(OPENTLV_OK,
              opentlv_element_write(expected.data(), expected.size(), &config, &source, &count));
    opentlv::diagnostic details{};
    ASSERT_EQ(opentlv::result::buffer_too_short,
              opentlv::write(format, {}, element, written, &details));
    EXPECT_EQ(count, written);
    const auto untouched = one_shot;
    ASSERT_EQ(opentlv::result::buffer_too_short,
              opentlv::write(format, {one_shot.data(), count - 1}, element, written, &details));
    EXPECT_EQ(count, written);
    EXPECT_EQ(untouched, one_shot);
    ASSERT_EQ(opentlv::result::ok, opentlv::write(format, {one_shot.data(), one_shot.size()},
                                                  element, written, &details));
    EXPECT_EQ(opentlv::result::ok, details.result);
    EXPECT_EQ(count, written);
    EXPECT_EQ(expected, one_shot);
    one_shot = untouched;
    written = 0;
    ASSERT_EQ(opentlv::result::ok,
              opentlv::write(format, {one_shot.data(), one_shot.size()}, element, written));
    EXPECT_EQ(count, written);
    EXPECT_EQ(expected, one_shot);
    {
        opentlv::writer cursor;
        ASSERT_EQ(opentlv::result::ok, cursor.init(format, {stream.data(), stream.size()}));
        format = {};
        ASSERT_EQ(opentlv::result::ok, cursor.write(element));
        EXPECT_EQ(opentlv::result::buffer_too_short, cursor.write(element, &details));
        EXPECT_EQ(opentlv::result::buffer_too_short, cursor.write(element));
        EXPECT_EQ(count, cursor.position());
        EXPECT_EQ(count, details.offset);
        EXPECT_EQ(count, details.required);
        EXPECT_EQ(stream.size() - count, details.available);
    }
    EXPECT_EQ(expected, stream);
}

TEST(CppWriter, OneShotFailuresMatchCResultsAndDiagnostics)
{
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    const std::uint8_t tag = 0xa1;
    const opentlv::element_view empty{{&tag, 1}, {}};
    const std::array<std::uint8_t, 256> long_value{};
    const struct {
        opentlv::fixed_format format;
        opentlv::element_view element;
        std::size_t capacity;
        opentlv_result_t expected;
    } cases[] = {
        {{}, empty, 3, OPENTLV_ERR_INVALID_ARG},
        {format, {{&tag, 1}, {nullptr, 1}}, 3, OPENTLV_ERR_NULL_ARG},
        {format, {{&tag, 0}, {}}, 3, OPENTLV_ERR_INVALID_TAG_SIZE},
        {format,
         {{&tag, 1}, {long_value.data(), long_value.size()}},
         3,
         OPENTLV_ERR_INVALID_LENGTH},
        {format, empty, 1, OPENTLV_ERR_BUFFER_TOO_SHORT},
    };

    const std::array<std::uint8_t, 3> original{0x11, 0x22, 0x33};
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.expected);
        const auto config = opentlv::to_c(entry.format);
        const auto source = opentlv::to_c(entry.element);
        auto c_bytes = original, bytes = original;
        std::size_t c_written = 91, written = 91;
        opentlv_diagnostic_t c_details{};
        opentlv::diagnostic details{opentlv::result::ok, opentlv::diagnostic_field::length, 3, 5,
                                    1};
        const auto c_result = opentlv_element_write_with_diagnostic(
            c_bytes.data(), entry.capacity, &config, &source, &c_written, &c_details);
        ASSERT_EQ(entry.expected, c_result);
        EXPECT_EQ(opentlv::from_c(c_result),
                  opentlv::write(entry.format, {bytes.data(), entry.capacity}, entry.element,
                                 written, &details));
        EXPECT_EQ(opentlv::from_c(c_details.result), details.result);
        EXPECT_EQ(opentlv::from_c(c_details.field), details.field);
        EXPECT_EQ(c_details.offset, details.offset);
        EXPECT_EQ(c_details.required, details.required);
        EXPECT_EQ(c_details.available, details.available);
        EXPECT_EQ(c_written, written);
        EXPECT_EQ(original, bytes);

        bytes = original;
        written = 91;
        EXPECT_EQ(
            opentlv::from_c(c_result),
            opentlv::write(entry.format, {bytes.data(), entry.capacity}, entry.element, written));
        EXPECT_EQ(c_written, written);
        EXPECT_EQ(original, bytes);
    }
}

TEST(CppWriter, AppendsEmptyAndNonEmptyValuesAcrossAnInvalidElement)
{
    const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
    const std::uint8_t tag = 0xa1, other_tag = 0xb2;
    const std::uint8_t payload[] = {0x07, 0x00};
    const opentlv::element_view empty{{&tag, 1}, {nullptr, 0}};
    const opentlv::element_view nonempty{{&other_tag, 1}, {payload, sizeof payload}};
    std::array<std::uint8_t, 6> output{};
    output.fill(0xdd);
    auto c_output = output;
    const auto c_format = opentlv::to_c(format);
    opentlv_writer_t c_writer{};
    opentlv::writer cursor;
    ASSERT_EQ(OPENTLV_OK,
              opentlv_writer_init(&c_writer, c_output.data(), c_output.size(), &c_format));
    ASSERT_EQ(opentlv::result::ok, cursor.init(format, {output.data(), output.size()}));
    const auto append = [&](const opentlv::element_view &element,
                            opentlv_result_t expected_result) {
        SCOPED_TRACE(c_writer.pos);
        const auto c_element = opentlv::to_c(element);
        const auto result = opentlv_writer_write(&c_writer, &c_element);
        EXPECT_EQ(expected_result, result);
        EXPECT_EQ(opentlv::from_c(result), cursor.write(element));
        EXPECT_EQ(c_writer.pos, cursor.position());
        EXPECT_EQ(c_output, output);
    };

    append(empty, OPENTLV_OK);
    EXPECT_EQ(2u, cursor.position());
    const auto committed = output;
    append({}, OPENTLV_ERR_INVALID_TAG_SIZE);
    EXPECT_EQ(2u, cursor.position());
    EXPECT_EQ(committed, output);
    append(nonempty, OPENTLV_OK);
    EXPECT_EQ(output.size(), cursor.position());
    const std::array<std::uint8_t, 6> expected{0xa1, 0x00, 0xb2, 0x02, 0x07, 0x00};
    EXPECT_EQ(expected, output);
}

TEST(CppWriter, ReinitializationSwitchesBufferAndFormatOnlyOnSuccess)
{
    const opentlv::fixed_format first_format{{1}, {1, opentlv::byte_order::little_endian}};
    const opentlv::fixed_format second_format{{1}, {2, opentlv::byte_order::big_endian}};
    const std::uint8_t tag = 0xa5, value = 0xf0;
    const opentlv::element_view element{{&tag, 1}, {&value, 1}};
    std::array<std::uint8_t, 6> first{};
    std::array<std::uint8_t, 4> second{1, 2, 3, 4};
    const auto untouched = second;
    opentlv::writer cursor;
    ASSERT_EQ(opentlv::result::ok, cursor.init(first_format, {first.data(), first.size()}));
    ASSERT_EQ(opentlv::result::ok, cursor.write(element));
    EXPECT_EQ(opentlv::result::invalid_arg, cursor.init({}, {second.data(), second.size()}));
    EXPECT_EQ(3u, cursor.position());
    const auto retained = cursor.format();
    EXPECT_EQ(first_format.identifier.size, retained.identifier.size);
    EXPECT_EQ(first_format.length.size, retained.length.size);
    EXPECT_EQ(first_format.length.order, retained.length.order);
    ASSERT_EQ(opentlv::result::ok, cursor.write(element));
    const std::array<std::uint8_t, 6> expected_first{0xa5, 1, 0xf0, 0xa5, 1, 0xf0};
    EXPECT_EQ(expected_first, first);
    ASSERT_EQ(opentlv::result::ok, cursor.init(second_format, {second.data(), second.size()}));
    EXPECT_EQ(untouched, second);
    EXPECT_EQ(0u, cursor.position());
    EXPECT_EQ(second_format.length.size, cursor.format().length.size);
    EXPECT_EQ(second_format.length.order, cursor.format().length.order);
    ASSERT_EQ(opentlv::result::ok, cursor.write(element));
    EXPECT_EQ(second.size(), cursor.position());
    const std::array<std::uint8_t, 4> expected_second{0xa5, 0, 1, 0xf0};
    EXPECT_EQ(expected_second, second);
    EXPECT_EQ(expected_first, first);
}

TEST(CppWriter, CopiesSharedSourceBytesAndAppendsFromTheCommittedPrefix)
{
    std::array<std::uint8_t, 8> c_output{}, output{};
    opentlv_writer_t c_writer{};
    opentlv::writer cursor;
    {
        const opentlv::fixed_format format{{1}, {1, opentlv::byte_order::big_endian}};
        const auto c_format = opentlv::to_c(format);
        ASSERT_EQ(OPENTLV_OK,
                  opentlv_writer_init(&c_writer, c_output.data(), c_output.size(), &c_format));
        ASSERT_EQ(opentlv::result::ok, cursor.init(format, {output.data(), output.size()}));
        const std::uint8_t source[] = {0xab, 0xcd};
        const opentlv::element_view element{{source, 1}, {source, sizeof source}};
        const auto c_element = opentlv::to_c(element);
        ASSERT_EQ(OPENTLV_OK, opentlv_writer_write(&c_writer, &c_element));
        ASSERT_EQ(opentlv::result::ok, cursor.write(element));
    }
    ASSERT_EQ(4u, c_writer.pos);
    ASSERT_EQ(4u, cursor.position());

    const opentlv_element_t c_prefix{{c_output.data(), 1}, {c_output.data() + 2, 2}};
    const opentlv::element_view prefix{{output.data(), 1}, {output.data() + 2, 2}};
    ASSERT_EQ(OPENTLV_OK, opentlv_writer_write(&c_writer, &c_prefix));
    ASSERT_EQ(opentlv::result::ok, cursor.write(prefix));
    const std::array<std::uint8_t, 8> expected{0xab, 2, 0xab, 0xcd, 0xab, 2, 0xab, 0xcd};
    EXPECT_EQ(expected.size(), c_writer.pos);
    EXPECT_EQ(expected.size(), cursor.position());
    EXPECT_EQ(expected, c_output);
    EXPECT_EQ(expected, output);
}
} // namespace
