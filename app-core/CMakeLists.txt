# =============================================================================
# Application Core
# =============================================================================

file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

add_library(imcsim-core-lib
        STATIC
            ${CORE_SOURCES}
)

target_include_directories(imcsim-core-lib
        PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# =============================================================================
# Bundled cabinet impulse response
# =============================================================================

# The default guitar cabinet IR is compiled in as a byte array, like the bundled fonts, so it works offline and from
# any working directory without loose data files next to the binary
set(DEFAULT_CABINET_IR_FILE "${PROJECT_SOURCE_DIR}/assets/ir/4x12_british.wav")
file(READ "${DEFAULT_CABINET_IR_FILE}" default_cabinet_ir_hex HEX)
string(LENGTH "${default_cabinet_ir_hex}" default_cabinet_ir_hex_length)
math(EXPR DEFAULT_CABINET_IR_SIZE "${default_cabinet_ir_hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," DEFAULT_CABINET_IR_BYTES "${default_cabinet_ir_hex}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DEFAULT_CABINET_IR_FILE}")
configure_file(ir_files.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/ir_files.h @ONLY)

# =============================================================================
# Bundled audio test samples
# =============================================================================

# Built-in WAV test samples are compiled in as byte arrays, like the cabinet IR, so presets work offline from any
# working directory
set(GUITAR_NOTE_A3_FILE "${PROJECT_SOURCE_DIR}/assets/samples/guitar_note_a3.wav")
file(READ "${GUITAR_NOTE_A3_FILE}" guitar_note_a3_hex HEX)
string(LENGTH "${guitar_note_a3_hex}" guitar_note_a3_hex_length)
math(EXPR GUITAR_NOTE_A3_SIZE "${guitar_note_a3_hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," GUITAR_NOTE_A3_BYTES "${guitar_note_a3_hex}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${GUITAR_NOTE_A3_FILE}")
configure_file(sample_files.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/sample_files.h @ONLY)

# ngspice runs as a shared library: pkg-config finds it on Linux and macOS, and on Windows the build of
# vendor/ngspice-windows (see the README there) is linked, and its DLL copied next to the binaries on every build
if(WIN32)
    set(NGSPICE_WINDOWS_DIR "${PROJECT_SOURCE_DIR}/vendor/ngspice-windows")
    add_library(ngspice UNKNOWN IMPORTED)
    set_target_properties(ngspice PROPERTIES
            IMPORTED_LOCATION "${NGSPICE_WINDOWS_DIR}/lib/ngspice.lib"
            INTERFACE_INCLUDE_DIRECTORIES "${NGSPICE_WINDOWS_DIR}/include"
    )
    set(NGSPICE_LINK_TARGET ngspice)
    # ngspice opens the digital code models by a name relative to the program, so they sit next to it as well
    add_custom_target(ngspice-runtime
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${NGSPICE_WINDOWS_DIR}/bin/ngspice.dll"
                    "${NGSPICE_WINDOWS_DIR}/bin/digital.cm" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            VERBATIM
    )
    add_dependencies(imcsim-core-lib ngspice-runtime)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(NGSPICE REQUIRED IMPORTED_TARGET ngspice)
    set(NGSPICE_LINK_TARGET PkgConfig::NGSPICE)
    # The macOS bundle carries the library, so the install rules of the project need its file and prefix
    if(APPLE)
        set(ngspice_library ${NGSPICE_LINK_LIBRARIES})
        list(FILTER ngspice_library INCLUDE REGEX "ngspice")
        set(NGSPICE_LIBRARY_FILE ${ngspice_library} PARENT_SCOPE)
        set(NGSPICE_PREFIX ${NGSPICE_PREFIX} PARENT_SCOPE)
    endif()
endif()

# The simulation service runs jobs on a worker thread
find_package(Threads REQUIRED)

target_link_libraries(imcsim-core-lib
        PUBLIC
            Threads::Threads
            nodalys
        PRIVATE
            ${NGSPICE_LINK_TARGET}
)

imcsim_target_coverage(imcsim-core-lib)
