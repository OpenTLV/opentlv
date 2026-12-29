# Check the production target inventory against the source tree. The glob is
# a test oracle only. Duplicates also fail the sorted-list comparison.
set(core_inputs "")
set(registered ${opentlv_umbrella_headers})
foreach(target IN LISTS opentlv_module_targets)
    foreach(role IN ITEMS SOURCES OPENTLV_PUBLIC_HEADERS OPENTLV_DETAIL_HEADERS OPENTLV_PRIVATE_HEADERS)
        get_property(files TARGET ${target} PROPERTY ${role})
        list(APPEND registered ${files})
        if(target STREQUAL "opentlv_core")
            list(APPEND core_inputs ${files})
        endif()
    endforeach()
endforeach()
file(GLOB_RECURSE inputs RELATIVE "${OpenTLV_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${OpenTLV_SOURCE_DIR}/include/*.h" "${OpenTLV_SOURCE_DIR}/include/*.hpp"
    "${OpenTLV_SOURCE_DIR}/src/*.h" "${OpenTLV_SOURCE_DIR}/src/*.c")
# Generated outputs belong to the binary tree and have no source-tree entry.
foreach(input IN LISTS registered)
    if(IS_ABSOLUTE "${input}")
        get_source_file_property(generated "${input}" DIRECTORY "${OpenTLV_SOURCE_DIR}" GENERATED)
        if(NOT generated)
            message(FATAL_ERROR "Expected a generated module input: ${input}")
        endif()
        list(APPEND inputs "${input}")
    endif()
endforeach()
list(REMOVE_DUPLICATES inputs)
list(SORT inputs)
list(SORT registered)
if(NOT registered STREQUAL inputs)
    message(FATAL_ERROR "Module inventory differs from the Library tree:\n"
        "  Registered: ${registered}\n  Library tree: ${inputs}")
endif()

# Compile the complete Core module with only its own inputs in the include
# search path. Key the staging directory by membership to exclude stale files
# after a header changes owners in an incremental build.
string(SHA256 membership "${core_inputs}")
string(SUBSTRING "${membership}" 0 12 membership)
set(stage "${CMAKE_CURRENT_BINARY_DIR}/${membership}")
set(staged_inputs "")
foreach(input IN LISTS core_inputs)
    if(IS_ABSOLUTE "${input}")
        file(RELATIVE_PATH name "${OpenTLV_BINARY_DIR}" "${input}")
        if(name MATCHES "^[.][.]")
            message(FATAL_ERROR "Generated input is outside the build tree: ${input}")
        endif()
        get_filename_component(parent "${stage}/${name}" DIRECTORY)
        add_custom_command(OUTPUT "${stage}/${name}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${parent}"
            COMMAND "${CMAKE_COMMAND}" -E copy "${input}" "${stage}/${name}"
            DEPENDS opentlv_core "${input}" VERBATIM)
    else()
        set(name "${input}")
        configure_file("${OpenTLV_SOURCE_DIR}/${name}" "${stage}/${name}" COPYONLY)
    endif()
    list(APPEND staged_inputs "${stage}/${name}")
endforeach()
add_library(composition_core STATIC ${staged_inputs})
target_include_directories(composition_core PUBLIC "${stage}/include")
set_target_properties(composition_core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)

# Include every public Core root in the appropriate language, including
# headers outside the generic format consumer's own include chain.
get_property(headers TARGET opentlv_core PROPERTY OPENTLV_PUBLIC_HEADERS)
set(c_includes "")
set(cpp_includes "")
foreach(header IN LISTS headers)
    if(IS_ABSOLUTE "${header}")
        file(RELATIVE_PATH name "${OpenTLV_BINARY_DIR}/include" "${header}")
    else()
        string(REGEX REPLACE "^include/" "" name "${header}")
    endif()
    if(header MATCHES "[.]h$")
        string(APPEND c_includes "#include <${name}>\n")
    else()
        string(APPEND cpp_includes "#include <${name}>\n")
    endif()
endforeach()
file(GENERATE OUTPUT "${stage}/headers.c" CONTENT "${c_includes}")
file(GENERATE OUTPUT "${stage}/headers.cpp" CONTENT "${c_includes}${cpp_includes}")
add_executable(composition_core_c ../core/format_arguments.c "${stage}/headers.c")
add_executable(composition_core_cpp ../package/core.cpp "${stage}/headers.cpp")
set_target_properties(composition_core_c PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
set_target_properties(composition_core_cpp PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
foreach(target IN ITEMS composition_core_c composition_core_cpp)
    target_link_libraries(${target} PRIVATE composition_core)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES LABELS core)
endforeach()

# The generator itself needs only CMake. Use an independent JSON reader when
# running the integration check on development and CI hosts with Python.
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    set(generator_args -G "${CMAKE_GENERATOR}")
    if(CMAKE_GENERATOR_PLATFORM)
        list(APPEND generator_args -A "${CMAKE_GENERATOR_PLATFORM}")
    endif()
    if(CMAKE_GENERATOR_TOOLSET)
        list(APPEND generator_args -T "${CMAKE_GENERATOR_TOOLSET}")
    endif()
    add_test(NAME Amalgamation.Manifest COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/check_manifest.py" "${CMAKE_COMMAND}"
        "${CMAKE_CURRENT_BINARY_DIR}" ${generator_args})
endif()
