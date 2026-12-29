# Module inputs are relative to the project root unless generated in the build tree.
# .h and .hpp in PUBLIC_HEADERS are C API and C++ wrapper roots respectively.
# DETAIL_HEADERS ship to support includes. PRIVATE_HEADERS stay in the implementation.
set(opentlv_module_targets "")
function(opentlv_add_module module)
    set(target opentlv_${module})
    add_library(${target} ${ARGN})
    add_library(OpenTLV::${module} ALIAS ${target})
    set_target_properties(${target} PROPERTIES EXPORT_NAME ${module})
    set(opentlv_module_targets ${opentlv_module_targets} ${target} PARENT_SCOPE)
endfunction()

opentlv_add_module(core
    src/core/fixed.c
    src/core/format.c
    src/core/scan.c
    src/core/result.c
    src/core/size.c
    src/core/structure.c
    src/core/value.c
)
set_property(TARGET opentlv_core PROPERTY OPENTLV_PUBLIC_HEADERS
    include/opentlv/core/attributes.h
    include/opentlv/core/bytes.hpp
    include/opentlv/core/compiler.h
    include/opentlv/core/diagnostic.h
    include/opentlv/core/diagnostic.hpp
    include/opentlv/core/element.h
    include/opentlv/core/element.hpp
    include/opentlv/core/endian.h
    include/opentlv/core/endian.hpp
    include/opentlv/core/export.h
    include/opentlv/core/field/fixed.h
    include/opentlv/core/field/fixed.hpp
    include/opentlv/core/format.h
    include/opentlv/core/format.hpp
    include/opentlv/core/formats/fixed.h
    include/opentlv/core/formats/fixed.hpp
    include/opentlv/core/length.h
    include/opentlv/core/length.hpp
    include/opentlv/core/result.h
    include/opentlv/core/result.hpp
    include/opentlv/core/size.h
    include/opentlv/core/size.hpp
    include/opentlv/core/structure.h
    include/opentlv/core/structure.hpp
    include/opentlv/core/tag.h
    include/opentlv/core/tag.hpp
    include/opentlv/core/value.h
    include/opentlv/core/value.hpp
)
set_property(TARGET opentlv_core PROPERTY OPENTLV_DETAIL_HEADERS
    include/opentlv/core/detail/framing.h
)
set_property(TARGET opentlv_core PROPERTY OPENTLV_PRIVATE_HEADERS
    src/core/internal/fixed.h
    src/core/internal/validation.h
)
# CMake 3.15 rejects C++ compile features when the consumer enables only C.
target_compile_features(opentlv_core INTERFACE "$<$<BOOL:$<CXX_COMPILER_ID>>:cxx_std_17>")

opentlv_add_module(ber src/core/ber.c)
set_property(TARGET opentlv_ber PROPERTY OPENTLV_PUBLIC_HEADERS
    include/opentlv/core/formats/ber.h
    include/opentlv/core/formats/ber.hpp
)
set_property(TARGET opentlv_ber PROPERTY OPENTLV_PRIVATE_HEADERS
    src/core/internal/variable.h
)
target_link_libraries(opentlv_ber PUBLIC opentlv_core)

opentlv_add_module(io
    src/io/reader/reader.c
    src/io/reader/tree_reader.c
    src/io/writer/tree_writer.c
    src/io/writer/writer.c
)
set_property(TARGET opentlv_io PROPERTY OPENTLV_DETAIL_HEADERS
    include/opentlv/io/detail/diagnostic_access.hpp
)
set_property(TARGET opentlv_io PROPERTY OPENTLV_PUBLIC_HEADERS
    include/opentlv/io/export.h
    include/opentlv/io/reader/reader.h
    include/opentlv/io/reader/reader.hpp
    include/opentlv/io/reader/tree_reader.h
    include/opentlv/io/reader/tree_reader.hpp
    include/opentlv/io/writer/tree_writer.h
    include/opentlv/io/writer/tree_writer.hpp
    include/opentlv/io/writer/writer.h
    include/opentlv/io/writer/writer.hpp
)
set_property(TARGET opentlv_io PROPERTY OPENTLV_PRIVATE_HEADERS
    src/core/internal/diagnostic.h
    src/core/internal/fixed_reader.h
    src/core/internal/fixed_writer.h
)
target_link_libraries(opentlv_io PUBLIC opentlv_core)

# Clients can link one copy of the generic cursors independently of the Fixed IO library.
opentlv_add_module(format_io src/io/format_io.c)
set_property(TARGET opentlv_format_io PROPERTY OPENTLV_DETAIL_HEADERS
    include/opentlv/io/detail/format_io.h
)
set_property(TARGET opentlv_format_io PROPERTY OPENTLV_PUBLIC_HEADERS
    include/opentlv/io/format_io.h
    include/opentlv/io/format_io.hpp
)
target_link_libraries(opentlv_format_io PUBLIC opentlv_core)
target_compile_definitions(opentlv_format_io PUBLIC OPENTLV_LINKED_FORMAT_IO)

# Document exposes Core types and uses IO internally for wire import and encoding.
opentlv_add_module(document
    src/document/document.c
    src/document/editing.c
    src/document/encode.c
    src/document/format_encode.c
    src/document/import.c
    src/document/navigation.c
)
set_property(TARGET opentlv_document PROPERTY OPENTLV_PUBLIC_HEADERS
    include/opentlv/document/document.h
    include/opentlv/document/document.hpp
    include/opentlv/document/encode.h
    include/opentlv/document/export.h
    include/opentlv/document/import.h
)
set_property(TARGET opentlv_document PROPERTY OPENTLV_PRIVATE_HEADERS
    src/document/internal/storage.h
)
target_link_libraries(opentlv_document PUBLIC opentlv_core PRIVATE opentlv_io opentlv_format_io)

# Convenience includes for the modular distribution only.
set(opentlv_umbrella_headers
    include/opentlv/tlv.h
    include/opentlv/tlv.hpp
)
