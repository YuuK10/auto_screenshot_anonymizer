/caveman

# M1 — Capture module (agent A)

Goal: global hotkeys, screen capture and the region overlay with window snapping and magnifier,
implementing `src/common/CaptureApi.h`. Read `docs/PLAN.md` §3.5, §3.6, §7 M1, §9.

Owned: `src/capture/**`, `tests/capture/**`. Touch nothing else.
Contract: `src/common/CaptureApi.h` (implement all of it). Replace `src/capture/CaptureStub.cpp`.
Tests: add `tests/capture/CMakeLists.txt` using `aa_add_test(<name> SOURCES ... LIBS aa_capture)`
(defined in `tests/CMakeLists.txt`).

Steps (commit after each):
1. Hotkeys. Parse QKeySequence portable text ("Print", "Ctrl+Print", "Shift+Print", any
   key + modifiers) into a virtual-key code + modifier set. Install `WH_KEYBOARD_LL` on the GUI
   thread. On key-down of a configured combination: swallow it (return 1) and post the callback
   with a queued call. Never do work inside the hook (keep it under 1 ms, Windows silently drops
   slow hooks). Also swallow the matching key-up. Do not swallow combinations that are not
   configured. `installHotkeys` replaces previous bindings; `uninstallHotkeys` removes the hook.
   Keep the matching logic separate from the hook so it is testable.
   Test: `test_hotkeys` (parsing and matching).
2. Screen grab. BitBlt the whole virtual desktop in physical pixels (Qt 6 sets Per-Monitor-V2
   DPI awareness), and list monitor rectangles in physical pixels (EnumDisplayMonitors +
   GetMonitorInfo). Full screen = monitor under the cursor; all monitors = whole virtual desktop.
   Window list snapshot taken BEFORE the overlay is shown: visible, non-cloaked
   (DWMWA_CLOAKED), non-minimized top-level windows in z-order with
   DWMWA_EXTENDED_FRAME_BOUNDS, plus their visible child windows (controls). Exclude the app's
   own windows. Test: `test_snapping` on a synthetic window list (hit test returns the top-most,
   smallest rectangle under the point).
3. Overlay. One frameless, top-most tool window per monitor covering it exactly, showing the
   frozen capture slice dimmed. Hover highlights the snapped window/control (clipped to the
   monitor); a click without drag captures it; a drag selects a region limited to the monitor
   where the drag started, with a size label. Magnifier loupe (8x, about 120 px) near the cursor
   with crosshair and cursor coordinates in physical pixels, when `showMagnifier` is true.
   Esc or right-click cancels (callback not called). Map logical widget coordinates to physical
   pixels with each screen's devicePixelRatio and check them against the monitor rectangles of
   step 2. The result image is a crop of the frozen capture, never a new grab.
4. `startCapture` ignores calls while a capture is in progress.

Acceptance: `tools/build.ps1 -Test "test_hotkeys|test_snapping"` passes and the app builds.
Do not try to drive the UI; the orchestrator does the manual check.
