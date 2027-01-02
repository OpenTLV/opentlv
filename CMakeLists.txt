cmake_minimum_required(VERSION 3.15)
project(OpenTLV VERSION 0.4.0 LANGUAGES C)

if(OPENTLV_REQUIRE_LINUX_X64 AND NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND CMAKE_SIZEOF_VOID_P EQUAL 8))
    message(FATAL_ERROR "The Linux CI presets require an x86-64 target with 8-byte pointers")
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
option(BUILD_SHARED_LIBS "Build shared libraries" OFF)
option(OPENTLV_CHECK_PACKAGE "Run the Release C99 and C++17 package consumer checks" OFF)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    option(BUILD_TESTING "Build OpenTLV tests" OFF)
    set(opentlv_build_tests "${BUILD_TESTING}")
else()
    option(OPENTLV_BUILD_TESTS "Build OpenTLV tests in the parent project" OFF)
    set(opentlv_build_tests "${OPENTLV_BUILD_TESTS}")
endif()
option(OPENTLV_BUILD_BENCHMARKS "Build the Fixed TLV benchmark runner and fixture checker" OFF)
option(OPENTLV_BUILD_CALLGRIND "Build the Linux Fixed TLV instruction-count probe" OFF)
option(OPENTLV_BUILD_ALLOCATION_CHECKS "Check Fixed TLV calls for heap allocation with GDB" OFF)
option(OPENTLV_BUILD_FOOTPRINT "Measure Fixed TLV libraries and linked consumers" OFF)

include(cmake/modules.cmake)

foreach(target IN LISTS opentlv_module_targets)
    get_target_property(module ${target} EXPORT_NAME)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED YES
        C_EXTENSIONS NO
    )
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    )

    if(BUILD_SHARED_LIBS)
        string(TOUPPER "${module}" module_upper)
        set(api OPENTLV_${module_upper}_API)
        if(WIN32)
            target_compile_definitions(${target}
                PRIVATE "${api}=__declspec(dllexport)"
                INTERFACE "${api}=__declspec(dllimport)"
            )
        elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            set_target_properties(${target} PROPERTIES C_VISIBILITY_PRESET hidden)
            target_compile_definitions(${target} PUBLIC
                "${api}=__attribute__((visibility(\"default\")))"
            )
        endif()
    endif()
endforeach()

include(cmake/amalgamation.cmake)
opentlv_add_amalgamation()

# Resolve shared module dependencies beside the installed libraries.
if(BUILD_SHARED_LIBS AND APPLE)
    set_target_properties(${opentlv_module_targets} PROPERTIES INSTALL_NAME_DIR "@rpath" INSTALL_RPATH "@loader_path")
elseif(BUILD_SHARED_LIBS AND UNIX)
    set_target_properties(opentlv_ber opentlv_io opentlv_format_io opentlv_document PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()

install(TARGETS ${opentlv_module_targets} EXPORT OpenTLVTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(DIRECTORY include/opentlv DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp"
)
install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/OpenTLV")
set(opentlv_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/OpenTLV")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/OpenTLVConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY ExactVersion
)
export(EXPORT OpenTLVTargets
    FILE "${CMAKE_CURRENT_BINARY_DIR}/OpenTLVConfig.cmake"
    NAMESPACE OpenTLV::
)
install(EXPORT OpenTLVTargets
    FILE OpenTLVConfig.cmake
    NAMESPACE OpenTLV::
    DESTINATION "${opentlv_package_dir}"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/OpenTLVConfigVersion.cmake"
    DESTINATION "${opentlv_package_dir}"
)

if(OPENTLV_BUILD_BENCHMARKS OR OPENTLV_BUILD_CALLGRIND
        OR OPENTLV_BUILD_ALLOCATION_CHECKS OR OPENTLV_BUILD_FOOTPRINT)
    set(opentlv_measurements_enabled ON)
else()
    set(opentlv_measurements_enabled OFF)
endif()
if(opentlv_build_tests OR opentlv_measurements_enabled)
    enable_language(CXX)
    enable_testing()
endif()
if(opentlv_build_tests)
    add_subdirectory(tests)
endif()
if(opentlv_measurements_enabled)
    add_subdirectory(benchmarks)
endif()

if(OPENTLV_CHECK_PACKAGE)
    enable_testing()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(package_options --check-symbols)
    if(BUILD_SHARED_LIBS)
        list(APPEND package_options --shared)
    endif()
    add_test(NAME package-consumers COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_cmake_package.py" ${package_options})
    # Independent consumer projects must target the same generator and architecture.
    set_property(TEST package-consumers PROPERTY ENVIRONMENT
        "CMAKE_GENERATOR=${CMAKE_GENERATOR}"
        "CMAKE_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
        "CMAKE_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
        "CMAKE_GENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}")
    math(EXPR package_bits "8 * ${CMAKE_SIZEOF_VOID_P}")
    message(STATUS "Release package consumers: ${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}, "
        "${CMAKE_SYSTEM_PROCESSOR} ${CMAKE_GENERATOR_PLATFORM}, ${package_bits}-bit, BUILD_SHARED_LIBS=${BUILD_SHARED_LIBS}")
endif()
