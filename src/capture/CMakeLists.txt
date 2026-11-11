# Capture module (agent A): global hotkeys, screen grab, region overlay.
add_library(aa_capture STATIC
    HotkeyMatcher.h HotkeyMatcher.cpp
    CursorNudge.h CursorNudge.cpp
    KeyboardHook.cpp
    ScreenGrabber.h ScreenGrabber.cpp
    WindowList.h WindowList.cpp
    CaptureOverlay.h CaptureOverlay.cpp
    Capture.cpp
)
target_include_directories(aa_capture PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(aa_capture PUBLIC aa_common Qt6::Widgets PRIVATE user32 gdi32 dwmapi)
