# Shared contracts (orchestrator only).
add_library(aa_common STATIC
    Models.h Models.cpp
    AppSettings.h AppSettings.cpp
    DetectApi.h DetectOptions.cpp
    EditorApi.h
    CaptureApi.h
    SettingsApi.h
    FileNames.h FileNames.cpp
)
target_include_directories(aa_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(aa_common PUBLIC Qt6::Core Qt6::Gui)
