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
    # Offscreen platform for GUI tests (an argument would be rejected by QTEST_GUILESS_MAIN).
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

aa_add_test(test_common SOURCES test_common.cpp LIBS aa_common)

foreach(module capture editor detect settings)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt)
        add_subdirectory(${module})
    endif()
endforeach()
