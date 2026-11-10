# Settings module (agent E): settings dialog implementing src/common/SettingsApi.h.
add_library(aa_settings STATIC
    SettingsDialog.h SettingsDialog.cpp
    HotkeyEdit.h HotkeyEdit.cpp
)
target_include_directories(aa_settings PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# aa_editor: expandFilenamePattern() for the file name preview (same expansion as quick save).
target_link_libraries(aa_settings PUBLIC aa_common aa_detect aa_editor Qt6::Widgets user32)
