# Detect module (agent C): OCR + regex rules + Ollama + redaction.
add_library(aa_detect STATIC
    DetectInternal.h
    Rules.cpp
    TextHelpers.cpp
    Prompt.cpp
    Redact.cpp
    Detect.cpp
)
target_include_directories(aa_detect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(aa_detect PUBLIC aa_common Qt6::Core Qt6::Gui Qt6::Network)
