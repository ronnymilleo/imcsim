# =============================================================================
# Nodalys simulation engine (autonomous clean-room solver, zero dependencies)
# =============================================================================

file(GLOB_RECURSE NODALYS_SOURCES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS src/*.cpp)
# src/cli/ links CLI11 and builds into nodalys-cli-lib and nodalys-cli below
list(FILTER NODALYS_SOURCES EXCLUDE REGEX "^src/cli/")

add_library(nodalys STATIC
    ${NODALYS_SOURCES}
)

target_include_directories(nodalys
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(COMMAND imcsim_target_coverage)
    imcsim_target_coverage(nodalys)
endif()

# =============================================================================
# nodalys-cli executable (Standalone SPICE CLI)
# =============================================================================

# The command line is a library apart from main(), so the tests run it in their own process
file(GLOB_RECURSE NODALYS_CLI_SOURCES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS src/cli/*.cpp)
list(REMOVE_ITEM NODALYS_CLI_SOURCES src/cli/main.cpp)

add_library(nodalys-cli-lib STATIC
    ${NODALYS_CLI_SOURCES}
)

target_include_directories(nodalys-cli-lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(nodalys-cli-lib
    PUBLIC
        nodalys
    PRIVATE
        CLI11::CLI11
)

add_executable(nodalys-cli
    src/cli/main.cpp
)

set_target_properties(nodalys-cli PROPERTIES
    OUTPUT_NAME "nodalys"
)

target_link_libraries(nodalys-cli
    PRIVATE
        nodalys-cli-lib
)

if(COMMAND imcsim_target_coverage)
    imcsim_target_coverage(nodalys-cli-lib)
    imcsim_target_coverage(nodalys-cli)
endif()

# =============================================================================
# Testing
# =============================================================================

if(BUILD_TESTS)
    add_subdirectory(tests)
endif()
