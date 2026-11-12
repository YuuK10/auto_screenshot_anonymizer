# Test harness (orchestrator). Module test folders are owned by their module agent.
#
# aa_add_test(<name> SOURCES <files...> LIBS <targets...>)
#   Builds a Qt Test executable and registers it with CTest. Tests can use:
#     AA_GOLDEN_DIR   absolute path of tests/golden (expected outputs from python/make_golden.py)
#     AA_SAMPLES_DIR  absolute path of samples/
function(aa_add_test name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBS" ${ARGN})
    qt_add_executable(${name} ${T_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Test ${T_LIBS})
    target_compile_definitions(${name} PRIVATE
        AA_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden"
        AA_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/samples")
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/tests)
    add_test(NAME ${name} COMMAND ${name})
    # Headless platform for GUI tests (QTEST_MAIN). The vcpkg static qtbase does not build the
    # "offscreen" plugin (only windows, minimal, direct2d), and a missing platform plugin made
    # QTEST_MAIN tests hang. "minimal" renders with the raster engine, which is all tests need.
    # Selected through the environment: QTEST_GUILESS_MAIN rejects a -platform argument.
    if(TARGET Qt6::QMinimalIntegrationPlugin)
        qt_import_plugins(${name} INCLUDE Qt6::QMinimalIntegrationPlugin)
    endif()
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
endfunction()

aa_add_test(test_common SOURCES test_common.cpp LIBS aa_common)
# Guard: a QTEST_MAIN (QApplication) test must start and render headless.
aa_add_test(test_gui_platform SOURCES test_gui_platform.cpp LIBS Qt6::Widgets)
# Shared UI helpers (src/ui, orchestrator): window-modal dialogs never block other windows.
aa_add_test(test_dialogs SOURCES ui/test_dialogs.cpp LIBS aa_ui)

foreach(module capture editor editor/analysis detect settings)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt)
        add_subdirectory(${module})
    endif()
endforeach()
