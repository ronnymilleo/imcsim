# =============================================================================
# Tests
# =============================================================================

include(Catch)

file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

add_executable(imcsim-tests
            ${TEST_SOURCES}
)

# The oracle that rebuilds a response from its poles and zeros is shared with the Nodalys tests
target_sources(imcsim-tests
        PRIVATE
            ${PROJECT_SOURCE_DIR}/nodalys/tests/analyses/pz/pole_zero_oracle.cpp
)

target_include_directories(imcsim-tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${PROJECT_SOURCE_DIR}/nodalys/tests
)

# The circuits that tools/gui_check opens besides the examples, which the tests of the headless frame open as well
target_compile_definitions(imcsim-tests
        PRIVATE
            IMCSIM_GUI_CHECK_FIXTURES="${PROJECT_SOURCE_DIR}/tools/gui_check/fixtures"
)

target_link_libraries(imcsim-tests
        PRIVATE
            imcsim-gui-lib
            nlohmann_json::nlohmann_json
            Catch2::Catch2WithMain
)

imcsim_target_coverage(imcsim-tests)

# Under LeakSanitizer, the suppression file hides the leaks of libngspice itself; other builds ignore the variable.
# Force SDL's headless dummy audio driver so audio tests never depend on host sound hardware in CI
catch_discover_tests(imcsim-tests
        PROPERTIES
            ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan_suppressions.txt;SDL_AUDIO_DRIVER=dummy"
)
