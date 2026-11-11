cmake_minimum_required(VERSION 3.25)
project(AutoAnonymizer VERSION 0.1.0 LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "AutoAnonymizer is Windows only.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT (/MT) to match the vcpkg triplet x64-windows-static-release.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(FATAL_ERROR "Debug builds are not supported: dependencies are release-only. "
                        "Use RelWithDebInfo (preset 'default') or Release.")
endif()

add_compile_options(/utf-8 /W4 /permissive- /Zc:__cplusplus)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Concurrent Test)
qt_standard_project_setup()

enable_testing()

# Module libraries. Each module owns its own CMakeLists.txt (see CLAUDE.md, file ownership).
add_subdirectory(src/common)    # shared contracts (orchestrator)
add_subdirectory(src/ui)        # theme, style, icons, color button (orchestrator)
add_subdirectory(src/detect)    # OCR + rules + Ollama + redaction (agent C)
add_subdirectory(src/editor)    # editor window (agent B)
# Analysis integration (agent D, M4): library aa_analysis. Optional until the module exists.
if(EXISTS ${PROJECT_SOURCE_DIR}/src/editor/analysis/CMakeLists.txt)
    add_subdirectory(src/editor/analysis)
endif()
add_subdirectory(src/capture)   # hotkeys + capture overlay (agent A)
add_subdirectory(src/settings)  # settings dialog (agent E)
add_subdirectory(src/app)       # tray app executable (orchestrator)
add_subdirectory(tools/ui_preview)  # dev tool: UI screenshots in light and dark mode (orchestrator)
add_subdirectory(tests)
