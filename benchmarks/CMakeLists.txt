cmake_minimum_required(VERSION 3.19)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

set(OPENTLV_GOOGLE_BENCHMARK_VERSION 1.9.4)
include(metadata.cmake)
if(OPENTLV_BUILD_FOOTPRINT)
    add_subdirectory(footprint)
endif()
if(NOT (OPENTLV_BUILD_BENCHMARKS OR OPENTLV_BUILD_CALLGRIND OR OPENTLV_BUILD_ALLOCATION_CHECKS))
    return()
endif()

if(OPENTLV_BUILD_BENCHMARKS AND NOT opentlv_document_comparison)
    add_executable(opentlv_ber_write ber_write.c)
    target_link_libraries(opentlv_ber_write PRIVATE OpenTLV::ber)
    set_target_properties(opentlv_ber_write PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    add_executable(opentlv_ber_scan ber_scan.c)
    target_link_libraries(opentlv_ber_scan PRIVATE OpenTLV::ber)
    set_target_properties(opentlv_ber_scan PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
endif()

add_library(opentlv_benchmark_workloads STATIC adapter.c adapter.cpp fixtures.cpp)
set_target_properties(opentlv_benchmark_workloads PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
)
target_link_libraries(opentlv_benchmark_workloads PUBLIC OpenTLV::io)
# Structural workloads stay outside the v1 catalog and its performance protocol.
add_library(opentlv_structure_workloads STATIC structure.cpp)
set_target_properties(opentlv_structure_workloads PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
)
target_link_libraries(opentlv_structure_workloads PUBLIC OpenTLV::io)
# Document workloads hold the structural streams' trees in documents.
add_library(opentlv_document_workloads STATIC document.cpp)
set_target_properties(opentlv_document_workloads PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
)
target_link_libraries(opentlv_document_workloads PUBLIC opentlv_structure_workloads OpenTLV::document)
if(opentlv_build_tests AND OPENTLV_TEST_COVERAGE)
    # Consumers of coverage-instrumented static libraries need the gcov runtime.
    target_link_options(opentlv_benchmark_workloads INTERFACE --coverage)
    target_link_options(opentlv_structure_workloads INTERFACE --coverage)
endif()

if(OPENTLV_BUILD_ALLOCATION_CHECKS)
    include(allocations.cmake)
endif()

if(OPENTLV_BUILD_CALLGRIND)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "OPENTLV_BUILD_CALLGRIND requires Linux.")
    endif()
    find_path(OPENTLV_VALGRIND_INCLUDE_DIR valgrind/callgrind.h REQUIRED)
    add_executable(opentlv_callgrind callgrind.cpp)
    target_include_directories(opentlv_callgrind PRIVATE "${OPENTLV_VALGRIND_INCLUDE_DIR}")
    target_link_libraries(opentlv_callgrind PRIVATE opentlv_benchmark_workloads)
    set_target_properties(opentlv_callgrind PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_io>"
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
    )
    add_dependencies(opentlv_callgrind opentlv_benchmark_metadata)
    add_executable(opentlv_format_callgrind format_callgrind.c)
    target_include_directories(opentlv_format_callgrind PRIVATE "${OPENTLV_VALGRIND_INCLUDE_DIR}")
    target_link_libraries(opentlv_format_callgrind PRIVATE OpenTLV::io)
    set_target_properties(opentlv_format_callgrind PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    add_executable(opentlv_document_callgrind document_callgrind.cpp)
    target_include_directories(opentlv_document_callgrind PRIVATE "${OPENTLV_VALGRIND_INCLUDE_DIR}")
    target_link_libraries(opentlv_document_callgrind PRIVATE opentlv_document_workloads)
    set_target_properties(opentlv_document_callgrind PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_io>"
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    add_test(NAME CallgrindFixtures COMMAND opentlv_callgrind --list)
    set_tests_properties(CallgrindFixtures PROPERTIES LABELS benchmark)
endif()

if(NOT OPENTLV_BUILD_BENCHMARKS)
    return()
endif()

include(FetchContent)
set(OPENTLV_GOOGLE_BENCHMARK_URL
    "https://github.com/google/benchmark/archive/refs/tags/v${OPENTLV_GOOGLE_BENCHMARK_VERSION}.tar.gz"
    CACHE STRING "URL or absolute path to the Google Benchmark 1.9.4 source archive"
)

# Keep the framework private and static even when measuring shared OpenTLV.
function(add_google_benchmark)
    string(REPLACE "\\" "/" archive "${OPENTLV_GOOGLE_BENCHMARK_URL}")
    FetchContent_Declare(googlebenchmark
        URL "${archive}"
        URL_HASH SHA256=b334658edd35efcf06a99d9be21e4e93e092bd5f95074c1673d5c8705d95c104
    )
    set(BUILD_SHARED_LIBS OFF)
    set(BENCHMARK_ENABLE_TESTING OFF)
    set(BENCHMARK_ENABLE_INSTALL OFF)
    set(BENCHMARK_ENABLE_WERROR OFF)
    FetchContent_MakeAvailable(googlebenchmark)
endfunction()
add_google_benchmark()

add_executable(opentlv_check_fixtures check_fixtures.cpp)
target_link_libraries(opentlv_check_fixtures PRIVATE opentlv_benchmark_workloads)
add_executable(opentlv_benchmark google_benchmark.cpp)
target_link_libraries(opentlv_benchmark PRIVATE opentlv_benchmark_workloads benchmark::benchmark)
add_dependencies(opentlv_check_fixtures opentlv_benchmark_metadata)
add_dependencies(opentlv_benchmark opentlv_benchmark_metadata)
# Both executables must be beside the OpenTLV DLLs in Windows shared builds.
set_target_properties(opentlv_check_fixtures opentlv_benchmark PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_io>"
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
)
add_test(NAME BenchmarkFixtures COMMAND opentlv_check_fixtures)
add_test(NAME BenchmarkRunner COMMAND opentlv_benchmark --benchmark_min_time=32x)
set_tests_properties(BenchmarkFixtures BenchmarkRunner PROPERTIES LABELS benchmark)

add_executable(opentlv_structure_benchmark structure_benchmark.cpp)
target_link_libraries(opentlv_structure_benchmark PRIVATE opentlv_structure_workloads
                      benchmark::benchmark)
add_dependencies(opentlv_structure_benchmark opentlv_benchmark_metadata)
set_target_properties(opentlv_structure_benchmark PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_io>"
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
)
add_test(NAME StructureBenchmarkFixtures COMMAND opentlv_structure_benchmark --list)
add_test(NAME StructureBenchmarkRunner COMMAND opentlv_structure_benchmark --benchmark_min_time=32x)
set_tests_properties(StructureBenchmarkFixtures StructureBenchmarkRunner PROPERTIES LABELS benchmark)

add_executable(opentlv_document_benchmark document_benchmark.cpp)
target_link_libraries(opentlv_document_benchmark PRIVATE opentlv_document_workloads
                      benchmark::benchmark)
add_dependencies(opentlv_document_benchmark opentlv_benchmark_metadata)
set_target_properties(opentlv_document_benchmark PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:opentlv_io>"
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
)
add_test(NAME DocumentBenchmarkFixtures COMMAND opentlv_document_benchmark --list)
add_test(NAME DocumentBenchmarkRunner COMMAND opentlv_document_benchmark --benchmark_min_time=32x)
set_tests_properties(DocumentBenchmarkFixtures DocumentBenchmarkRunner PROPERTIES LABELS benchmark)
