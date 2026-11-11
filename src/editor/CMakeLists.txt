# Editor module (agent B): screenshot editor window implementing src/common/EditorApi.h.
add_library(aa_editor STATIC
    EditorApi.cpp
    EditorTypes.h
    EditorScene.h EditorScene.cpp
    EditorItems.h EditorItems.cpp
    EditorCommands.h EditorCommands.cpp
    EditorView.h EditorView.cpp
    EditorWindow.h EditorWindow.cpp
    EditorOutput.h EditorOutput.cpp
    ImageDialogs.h ImageDialogs.cpp
)
target_include_directories(aa_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(aa_editor PUBLIC aa_common aa_detect aa_ui Qt6::Widgets)
