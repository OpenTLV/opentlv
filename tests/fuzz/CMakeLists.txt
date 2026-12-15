cmake_minimum_required(VERSION 3.18)
project(OpenTLVFuzz LANGUAGES C CXX)

if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "Use Clang and Clang++ with libFuzzer, ASan and UBSan")
endif()

set(BUILD_TESTING OFF)
set(BUILD_SHARED_LIBS OFF)
if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    # Match the static CRT used by LLVM's Windows libFuzzer driver.
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
endif()
add_compile_options(-fsanitize=fuzzer-no-link,address,undefined
                    -fno-sanitize-recover=all -fno-omit-frame-pointer)
add_subdirectory(../.. opentlv EXCLUDE_FROM_ALL)

foreach(suite IN ITEMS reader writer tree_reader tree_writer document ber)
    set(target fuzz_${suite})
    if(suite MATCHES "^tree_" OR suite STREQUAL "document")
        # These harnesses reuse the C++17 integration test models.
        add_executable(${target} ${suite}.cpp)
        set_target_properties(${target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES
                              CXX_EXTENSIONS NO)
    else()
        add_executable(${target} ${suite}.c)
        set_target_properties(${target} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES
                              C_EXTENSIONS NO LINKER_LANGUAGE CXX)
    endif()
    if(suite STREQUAL "document")
        target_link_libraries(${target} PRIVATE OpenTLV::document)
    elseif(suite STREQUAL "ber")
        target_link_libraries(${target} PRIVATE OpenTLV::ber OpenTLV::format_io)
    else()
        target_link_libraries(${target} PRIVATE OpenTLV::io)
    endif()
    target_link_options(${target} PRIVATE -fsanitize=fuzzer,address,undefined)
endforeach()
