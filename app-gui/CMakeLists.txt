# =============================================================================
# Application GUI
# =============================================================================

file(GLOB_RECURSE GUI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

add_library(imcsim-gui-lib
        STATIC
            ${GUI_SOURCES}
)

target_include_directories(imcsim-gui-lib
        PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# =============================================================================
# Example schematics
# =============================================================================

# Each example is compiled in as a string, so the binary needs no data files next to it. Editing or adding an
# example reruns CMake on the next build
file(GLOB EXAMPLE_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/examples/*.imcsim)
set(EXAMPLE_FILE_ENTRIES "")
foreach(example_file IN LISTS EXAMPLE_FILES)
    get_filename_component(example_name ${example_file} NAME)
    file(READ ${example_file} example_text)
    string(APPEND EXAMPLE_FILE_ENTRIES "    {MakeExampleText(\"${example_name}\"), MakeExampleText(R\"imcsim(${example_text})imcsim\")},\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${example_file})
endforeach()
configure_file(example_files.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/example_files.h @ONLY)

# =============================================================================
# Ready blocks
# =============================================================================

# The ready logic blocks are compiled in the same way, each a file with one instance and its definition
file(GLOB READY_BLOCK_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ready_blocks/*.imcsim)
set(READY_BLOCK_FILE_ENTRIES "")
foreach(block_file IN LISTS READY_BLOCK_FILES)
    get_filename_component(block_name ${block_file} NAME)
    file(READ ${block_file} block_text)
    string(APPEND READY_BLOCK_FILE_ENTRIES "    {MakeReadyBlockText(\"${block_name}\"), MakeReadyBlockText(R\"imcsim(${block_text})imcsim\")},\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${block_file})
endforeach()
configure_file(ready_block_files.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/ready_block_files.h @ONLY)

# =============================================================================
# Bundled fonts
# =============================================================================

# The fonts are compiled in as byte arrays, like the examples, so text looks the same on every system
function(read_font_bytes font_file name)
    file(READ ${font_file} font_hex HEX)
    string(LENGTH "${font_hex}" hex_length)
    math(EXPR font_size "${hex_length} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," font_bytes "${font_hex}")
    set(${name}_BYTES "${font_bytes}" PARENT_SCOPE)
    set(${name}_SIZE ${font_size} PARENT_SCOPE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${font_file})
endfunction()
read_font_bytes(${PROJECT_SOURCE_DIR}/assets/fonts/Inter-Regular.ttf INTER_FONT)
read_font_bytes(${PROJECT_SOURCE_DIR}/assets/fonts/JetBrainsMono-Regular.ttf MONOSPACE_FONT)
configure_file(font_files.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/font_files.h @ONLY)

target_link_libraries(imcsim-gui-lib
        PUBLIC
            imcsim-core-lib
            imgui
            implot
        PRIVATE
            nlohmann_json::nlohmann_json
)

imcsim_target_coverage(imcsim-gui-lib)
