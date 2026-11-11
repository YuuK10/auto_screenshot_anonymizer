# Dev tool (orchestrator): renders the editor and settings dialog in light and dark mode to PNG.
# Usage: build/default/bin/ui_preview.exe samples/contact_card.png <output folder>
qt_add_executable(ui_preview main.cpp)
target_link_libraries(ui_preview PRIVATE aa_ui aa_editor aa_settings Qt6::Widgets)
set_target_properties(ui_preview PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
