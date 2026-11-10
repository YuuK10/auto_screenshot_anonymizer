# Analysis integration (agent D, M4): connects the editor's Analyze action to the detection
# pipeline through the AnalysisHandler / IEditorDocument contract (src/common/EditorApi.h).
add_library(aa_analysis STATIC
    ${PROJECT_SOURCE_DIR}/src/detect/AnalysisWorker.h
    ${PROJECT_SOURCE_DIR}/src/detect/AnalysisWorker.cpp
    AnalysisController.h AnalysisController.cpp
)
target_include_directories(aa_analysis PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/src/detect)
target_link_libraries(aa_analysis PUBLIC aa_common aa_detect aa_editor Qt6::Widgets)
