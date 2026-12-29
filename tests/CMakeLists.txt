# PRE_TEST discovers cases for the configuration selected by CTest.
cmake_minimum_required(VERSION 3.18)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
include(GoogleTest)
include(strict_compile_options.cmake)
add_subdirectory(composition)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/toolchain.txt"
    "C compiler: ${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}\n"
    "C++ compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\n"
    "System processor: ${CMAKE_SYSTEM_PROCESSOR}\n"
    "Generator platform: ${CMAKE_GENERATOR_PLATFORM}\n"
    "Pointer size (bytes): ${CMAKE_SIZEOF_VOID_P}\n"
)

set(OPENTLV_GOOGLETEST_URL
    "https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz"
    CACHE STRING "URL or absolute path to the GoogleTest 1.17.0 source archive"
)
# FetchContent writes this value into a generated CMake script.
string(REPLACE "\\" "/" googletest_url "${OPENTLV_GOOGLETEST_URL}")
FetchContent_Declare(googletest
    URL "${googletest_url}"
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
)

# These settings apply only in the test directory and its dependencies.
set(BUILD_SHARED_LIBS OFF)
set(BUILD_GMOCK OFF)
set(INSTALL_GTEST OFF)
set(gtest_force_shared_crt ON)
FetchContent_MakeAvailable(googletest)

# Compile both tree cursors together to catch collisions between file-local names.
add_library(opentlv_tree_single_tu OBJECT
    ../src/io/reader/tree_reader.c
    ../src/io/writer/tree_writer.c
)
target_include_directories(opentlv_tree_single_tu PRIVATE ../include)
set_target_properties(opentlv_tree_single_tu PROPERTIES
    UNITY_BUILD ON
    UNITY_BUILD_BATCH_SIZE 0
    C_STANDARD 99
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
)
opentlv_strict_compile_options(opentlv_tree_single_tu C)

# The storage tests reach the private Document storage through a C99 fixture
# library that compiles the same internal helpers as the production target.
add_library(opentlv_document_fixture STATIC document/fixture.c)
target_link_libraries(opentlv_document_fixture PUBLIC OpenTLV::document)
set_target_properties(opentlv_document_fixture PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
)

option(OPENTLV_TEST_COVERAGE "Measure Core, IO and Document across all contract tests with GCC" OFF)
if(OPENTLV_TEST_COVERAGE)
    # The fixture's copy of the storage helpers is measured like the library's.
    foreach(target IN ITEMS opentlv_core opentlv_ber opentlv_io opentlv_format_io opentlv_document opentlv_document_fixture)
        # The concurrent Document readers execute instrumented library code.
        target_compile_options(${target} PRIVATE -O0 --coverage -fprofile-update=atomic)
        target_link_options(${target} PRIVATE --coverage)
    endforeach()
    # Measure the header-defined C API with the exception-free control flow of its C99 callers.
    add_link_options(--coverage)
endif()

add_executable(opentlv_format_c_test core/format_arguments.c)
target_link_libraries(opentlv_format_c_test PRIVATE OpenTLV::core)
set_target_properties(opentlv_format_c_test PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_core>"
)
opentlv_strict_compile_options(opentlv_format_c_test C)
add_test(NAME GenericFormat.C99Arguments COMMAND opentlv_format_c_test)
set_tests_properties(GenericFormat.C99Arguments PROPERTIES LABELS core)

add_executable(opentlv_ber_fields_c_test core/ber_fields.c)
target_link_libraries(opentlv_ber_fields_c_test PRIVATE OpenTLV::ber)
set_target_properties(opentlv_ber_fields_c_test PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_ber>"
)
opentlv_strict_compile_options(opentlv_ber_fields_c_test C)
add_test(NAME BerFields.C99 COMMAND opentlv_ber_fields_c_test)
set_tests_properties(BerFields.C99 PROPERTIES LABELS core)

# Manual observer for the independent X.690/OpenSSL comparison.
add_executable(opentlv_ber_observe integration/ber_observe.c)
target_link_libraries(opentlv_ber_observe PRIVATE OpenTLV::ber)
set_target_properties(opentlv_ber_observe PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
opentlv_strict_compile_options(opentlv_ber_observe C)

add_executable(opentlv_ber_document_c_test integration/ber_document.c)
target_link_libraries(opentlv_ber_document_c_test PRIVATE OpenTLV::document OpenTLV::ber)
set_target_properties(opentlv_ber_document_c_test PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_document>"
)
opentlv_strict_compile_options(opentlv_ber_document_c_test C)
add_test(NAME Ber.DocumentBuilderFormAndCloseSpan COMMAND opentlv_ber_document_c_test)
set_tests_properties(Ber.DocumentBuilderFormAndCloseSpan PROPERTIES LABELS integration)

add_executable(opentlv_core_tests
    core/cpp_core_test.cpp
    core/cpp_fixed_test.cpp
    core/cpp_structure_test.cpp
    core/fixed_length_test.cpp
    core/fixed_measure_test.cpp
    core/format_test.cpp
    core/result_test.cpp
    core/size_test.cpp
    core/structure_test.cpp
    core/value_test.cpp
)
add_executable(opentlv_io_tests
    io/cpp_reader_test.cpp
    io/cpp_tree_reader_test.cpp
    io/cpp_tree_writer_test.cpp
    io/cpp_writer_test.cpp
    io/diagnostic_test.cpp
    io/format_io_test.cpp
    io/ber_stream_test.cpp
    io/ber_write_test.cpp
    io/reader_test.cpp
    io/tree_reader_test.cpp
    io/tree_writer_test.cpp
    io/writer_test.cpp
)

target_link_libraries(opentlv_io_tests PRIVATE OpenTLV::format_io OpenTLV::ber)

add_executable(opentlv_header_cursor_tests io/format_io_test.cpp io/ber_stream_test.cpp io/ber_write_test.cpp)
target_link_libraries(opentlv_header_cursor_tests PRIVATE OpenTLV::io OpenTLV::ber GTest::gtest_main)
set_target_properties(opentlv_header_cursor_tests PROPERTIES UNITY_BUILD ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_io>")
if(OPENTLV_TEST_COVERAGE)
    target_compile_options(opentlv_header_cursor_tests PRIVATE -O0 --coverage -fno-exceptions)
endif()
opentlv_strict_compile_options(opentlv_header_cursor_tests CXX)
add_test(NAME FormatIO.HeaderDefinedCursors COMMAND opentlv_header_cursor_tests)
set_tests_properties(FormatIO.HeaderDefinedCursors PROPERTIES LABELS io)

add_executable(opentlv_document_tests
    document/cpp_document_test.cpp
    document/editing_test.cpp
    document/encode_test.cpp
    document/format_test.cpp
    document/import_test.cpp
    document/lifecycle_test.cpp
    document/navigation_test.cpp
    document/storage_test.cpp
)
target_link_libraries(opentlv_document_tests PRIVATE opentlv_document_fixture)

add_executable(opentlv_integration_tests
    integration/ber_fields_test.cpp
    integration/ber_test.cpp
    integration/document_model_test.cpp
    integration/document_wire_test.cpp
    integration/encode_test.cpp
    integration/fixed_round_trip_test.cpp
    integration/import_model_test.cpp
    integration/import_test.cpp
    integration/structural_round_trip_test.cpp
    integration/structure_model_test.cpp
    integration/tree_reader_test.cpp
    integration/tree_writer_test.cpp
)
# The Document tests run beside the wire round trips. They compare Document
# editing and wire import with their models, encoding with the reference
# writer, and the wire functions together with literal vectors and a tree model.
target_link_libraries(opentlv_integration_tests PRIVATE OpenTLV::document OpenTLV::ber)
add_subdirectory(abi)

foreach(target IN ITEMS opentlv_core opentlv_ber opentlv_io opentlv_format_io opentlv_document opentlv_document_fixture)
    opentlv_strict_compile_options(${target} C)
endforeach()

function(register_opentlv_tests suite module)
    set(test_target opentlv_${suite}_tests)
    set_target_properties(${test_target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS OFF)
    target_link_libraries(${test_target} PRIVATE OpenTLV::${module} GTest::gtest_main)
    opentlv_strict_compile_options(${test_target} CXX)
    if(WIN32)
        # Windows must find the module DLLs during discovery and execution.
        set_target_properties(${test_target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_${module}>"
        )
    endif()
    gtest_discover_tests(${test_target}
        DISCOVERY_MODE PRE_TEST
        NO_PRETTY_VALUES
        PROPERTIES LABELS ${suite}
    )
endfunction()

register_opentlv_tests(core core)
register_opentlv_tests(io io)
register_opentlv_tests(document document)
register_opentlv_tests(integration io)
