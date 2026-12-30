# The C pair may depend on the hosted C99 headers and on no other library.
set(c99_headers assert.h complex.h ctype.h errno.h fenv.h float.h inttypes.h
    iso646.h limits.h locale.h math.h setjmp.h signal.h stdarg.h stdbool.h
    stddef.h stdint.h stdio.h stdlib.h string.h tgmath.h time.h wchar.h wctype.h)

# C++17 library and C compatibility headers ([headers], [depr.c.headers]).
set(cpp17_c_headers ${c99_headers} stdalign.h uchar.h)
set(cpp17_headers ${cpp17_c_headers}
    algorithm any array atomic bitset chrono codecvt complex condition_variable
    deque exception execution filesystem forward_list fstream functional future
    initializer_list iomanip ios iosfwd iostream istream iterator limits list
    locale map memory memory_resource mutex new numeric optional ostream queue
    random ratio regex scoped_allocator set shared_mutex sstream stack stdexcept
    streambuf string string_view strstream system_error thread tuple type_traits
    typeindex typeinfo unordered_map unordered_set utility valarray variant vector)
foreach(header IN LISTS cpp17_c_headers)
    get_filename_component(name "${header}" NAME_WE)
    list(APPEND cpp17_headers "c${name}")
endforeach()

# Translate a byte count in a logical preprocessing line back to the original
# input so that comments, continuations and notices are reproduced verbatim.
function(physical_offset input logical out)
    set(offset 0)
    while(logical GREATER 0)
        string(FIND "${input}" "\\\n" splice)
        if(splice LESS 0 OR splice GREATER_EQUAL logical)
            break()
        endif()
        math(EXPR advance "${splice} + 2")
        math(EXPR offset "${offset} + ${advance}")
        math(EXPR logical "${logical} - ${splice}")
        string(SUBSTRING "${input}" ${advance} -1 input)
    endwhile()
    math(EXPR offset "${offset} + ${logical}")
    set(${out} "${offset}" PARENT_SCOPE)
endfunction()

# Expand project includes at the point where their declarations or macros
# are needed. Only an unconditional expansion satisfies later includes.
function(expand_input path)
    set(expansion "" PARENT_SCOPE)
    if(path IN_LIST emitted)
        return()
    endif()
    if(path IN_LIST expanding)
        message(FATAL_ERROR "${path}: recursive include without a header guard")
    endif()
    list(APPEND expanding "${path}")
    if(guard_${path} AND NOT guard_${path} IN_LIST undefined_macros)
        list(APPEND emitted "${path}")
    endif()
    set(body "/* ${path} */\n")
    set(index 0)
    while(index LESS count_${path})
        string(APPEND body "${chunk_${path}_${index}}")
        set(child "${child_${path}_${index}}")
        set(unless "${unless_${path}_${index}}")
        # A target-supplied definition makes an immediate #ifndef include
        # unreachable unless an input can undefine that macro.
        if(child AND (unless STREQUAL "" OR NOT unless IN_LIST definitions OR unless IN_LIST undefined_macros))
            set(previous "${emitted}")
            expand_input("${child}")
            string(APPEND body "${expansion}")
            if(NOT leading_${path}_${index})
                set(emitted "${previous}")
            endif()
        endif()
        math(EXPR index "${index} + 1")
    endwhile()
    string(APPEND body "${tail_${path}}\n")
    set(expansion "${body}" PARENT_SCOPE)
    set(emitted "${emitted}" PARENT_SCOPE)
endfunction()

function(c_definitions modules property)
    set(definitions "")
    set(preamble "")
    foreach(module IN LISTS modules)
        foreach(def IN LISTS ${property}_${module})
            if(NOT def MATCHES "^([A-Za-z_][A-Za-z0-9_]*)(=(.*))?$")
                message(FATAL_ERROR "${module}: cannot emit C compile definition '${def}'")
            endif()
            set(name "${CMAKE_MATCH_1}")
            set(value "${CMAKE_MATCH_3}")
            if(NOT def MATCHES "=")
                set(value 1)
            endif()
            if(name IN_LIST definitions)
                if(NOT value STREQUAL value_${name})
                    message(FATAL_ERROR "Conflicting definitions of ${name} in the C composition")
                endif()
                continue()
            endif()
            list(APPEND definitions "${name}")
            set(value_${name} "${value}")
            string(APPEND preamble "#ifndef ${name}\n#define ${name} ${value}\n#endif\n")
        endforeach()
    endforeach()
    set(preamble "${preamble}" PARENT_SCOPE)
    set(definitions "${definitions}" PARENT_SCOPE)
endfunction()

function(stage_cpp_header)
    # opentlv.h supplies the C public roots (including unguarded generated
    # roots) and the target's interface definitions, including linked cursors.
    list(APPEND emitted ${c_public_roots})
    set(wrapper "${notice}#ifndef OPENTLV_AMALGAMATION_HPP\n#define OPENTLV_AMALGAMATION_HPP\n\n#include \"opentlv.h\"\n\n")
    foreach(path IN LISTS paths)
        if(role_${path} STREQUAL "public" AND owner_${path} IN_LIST exposed AND path MATCHES "[.]hpp$")
            expand_input("${path}")
            string(APPEND wrapper "${expansion}")
        endif()
    endforeach()
    string(APPEND wrapper "#endif /* OPENTLV_AMALGAMATION_HPP */")
    stage_file(opentlv.hpp "${wrapper}")
endfunction()

function(stage_sources)
    file(READ "${source_dir}/LICENSE" license)
    string(REPLACE "\r\n" "\n" license "${license}")
    set(notice "/*\n${license}*/\n\n")
    set(emitted "")
    set(c_public_roots "")
    c_definitions("${exposed}" INTERFACE_COMPILE_DEFINITIONS)
    set(header "${notice}#ifndef OPENTLV_AMALGAMATION_H\n#define OPENTLV_AMALGAMATION_H\n\n${preamble}")
    foreach(path IN LISTS paths)
        if(role_${path} STREQUAL "public" AND owner_${path} IN_LIST exposed AND path MATCHES "[.]h$")
            expand_input("${path}")
            list(APPEND c_public_roots "${path}")
            string(APPEND header "${expansion}")
        endif()
    endforeach()
    string(APPEND header "#endif /* OPENTLV_AMALGAMATION_H */")

    stage_cpp_header()

    c_definitions("${resolved}" COMPILE_DEFINITIONS)
    set(source "${notice}${preamble}#include \"opentlv.h\"\n\n")
    foreach(path IN LISTS paths)
        if(role_${path} STREQUAL "source" AND path MATCHES "[.]c$")
            expand_input("${path}")
            string(APPEND source "${expansion}")
        endif()
    endforeach()

    stage_file(opentlv.h "${header}")
    stage_file(opentlv.c "${source}")
endfunction()

function(stage_file file contents)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/composition.in" "${directory}/${file}.${suffix}.tmp"
        @ONLY NEWLINE_STYLE UNIX)
endfunction()
