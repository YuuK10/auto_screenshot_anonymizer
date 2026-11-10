# Editor module (agent B). M0 stub: replace with the real editor.
add_library(aa_editor STATIC EditorStub.cpp)
target_link_libraries(aa_editor PUBLIC aa_common aa_detect Qt6::Widgets)
