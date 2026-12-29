cmake_minimum_required(VERSION 3.15)
project(OpenTLVExamples LANGUAGES C CXX)

find_package(OpenTLV 0.4.0 EXACT CONFIG REQUIRED)

add_executable(opentlv-write write.c)
target_link_libraries(opentlv-write PRIVATE OpenTLV::io)
set_target_properties(opentlv-write PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)

add_executable(opentlv-read read.cpp)
target_link_libraries(opentlv-read PRIVATE OpenTLV::io)

add_executable(opentlv-write-cpp write.cpp)
target_link_libraries(opentlv-write-cpp PRIVATE OpenTLV::io)

add_executable(opentlv-tree tree.c)
target_link_libraries(opentlv-tree PRIVATE OpenTLV::io)
set_target_properties(opentlv-tree PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)

add_executable(opentlv-tree-cpp tree.cpp)
target_link_libraries(opentlv-tree-cpp PRIVATE OpenTLV::io)
add_executable(opentlv-document document.c)
target_link_libraries(opentlv-document PRIVATE OpenTLV::document)
set_target_properties(opentlv-document PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)

add_executable(opentlv-document-cpp document.cpp)
target_link_libraries(opentlv-document-cpp PRIVATE OpenTLV::document)
set_target_properties(opentlv-read opentlv-write-cpp opentlv-tree-cpp opentlv-document-cpp PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)

enable_testing()
add_executable(opentlv-ber ber.c)
add_executable(opentlv-ber-cpp ber.cpp)
set_target_properties(opentlv-ber PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)
set_target_properties(opentlv-ber-cpp PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS OFF)
foreach(target IN ITEMS opentlv-ber opentlv-ber-cpp)
    target_link_libraries(${target} PRIVATE OpenTLV::ber OpenTLV::format_io)
    add_test(NAME ${target} COMMAND ${target})
endforeach()
add_test(NAME opentlv-write COMMAND opentlv-write)
add_test(NAME opentlv-read COMMAND opentlv-read)
add_test(NAME opentlv-write-cpp COMMAND opentlv-write-cpp)
add_test(NAME opentlv-tree COMMAND opentlv-tree)
add_test(NAME opentlv-tree-cpp COMMAND opentlv-tree-cpp)
add_test(NAME opentlv-document COMMAND opentlv-document)
add_test(NAME opentlv-document-cpp COMMAND opentlv-document-cpp)
