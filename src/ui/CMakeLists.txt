# Shared look and feel (orchestrator): theme tokens + palette, application style, vector icons
# the color picker button and the window-modal dialog helpers (Dialogs.h). Used by the editor, the settings dialog and the tray app.
add_library(aa_ui STATIC
    Theme.h Theme.cpp
    AppStyle.h AppStyle.cpp
    Icons.h Icons.cpp
    ColorButton.h ColorButton.cpp
    Dialogs.h Dialogs.cpp
)
target_include_directories(aa_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(aa_ui PUBLIC Qt6::Widgets)
