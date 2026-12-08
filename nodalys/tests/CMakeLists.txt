# =============================================================================
# Nodalys Tests
# =============================================================================

include(Catch)

file(GLOB_RECURSE NODALYS_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

add_executable(nodalys-tests
    ${NODALYS_TEST_SOURCES}
)

target_include_directories(nodalys-tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/nodalys/src
)

target_link_libraries(nodalys-tests
    PRIVATE
        nodalys
        nodalys-cli-lib
        Catch2::Catch2WithMain
)

if(COMMAND imcsim_target_coverage)
    imcsim_target_coverage(nodalys-tests)
endif()


catch_discover_tests(nodalys-tests)
