# Detect module (agent C). M0 stub: replace with the real pipeline.
add_library(aa_detect STATIC DetectStub.cpp)
target_link_libraries(aa_detect PUBLIC aa_common Qt6::Core Qt6::Gui Qt6::Network)
