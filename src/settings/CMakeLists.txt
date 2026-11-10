# Settings module (agent E). M0 stub: replace with the real dialog.
add_library(aa_settings STATIC SettingsStub.cpp)
target_link_libraries(aa_settings PUBLIC aa_common aa_detect Qt6::Widgets)
