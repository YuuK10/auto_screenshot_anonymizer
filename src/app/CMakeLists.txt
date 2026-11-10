# Tray application executable (orchestrator).
qt_add_executable(AutoAnonymizer WIN32
    main.cpp
    TrayApp.h TrayApp.cpp
    Autostart.h Autostart.cpp
    ${PROJECT_SOURCE_DIR}/resources/app.rc
)
target_compile_definitions(AutoAnonymizer PRIVATE AA_VERSION="${PROJECT_VERSION}")
target_link_libraries(AutoAnonymizer PRIVATE
    aa_common aa_detect aa_editor aa_analysis aa_capture aa_settings
    Qt6::Widgets Qt6::Network Qt6::Concurrent)
set_target_properties(AutoAnonymizer PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
