# Capture module (agent A). M0 stub: replace with hook + overlay.
add_library(aa_capture STATIC CaptureStub.cpp)
target_link_libraries(aa_capture PUBLIC aa_common Qt6::Widgets)
