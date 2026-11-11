/caveman

# P1-capture-arrows — arrow keys move the cursor by one pixel in the capture overlay

## 1. Goal

In the region-capture overlay, the arrow keys move the mouse cursor by exactly one physical
screen pixel (Shift+arrow: 10 pixels), so the user can place the selection corners precisely,
before pressing the button or while dragging. Read `docs/PLAN.md` §3.6 and §7 M1 only.

## 2. Start

First, in your worktree, run `git merge --ff-only <contract commit>` (given in the prompt).
Your branch = your worktree branch.

## 3. Ownership

You own: `src/capture/**`, `tests/capture/**`.
Do not touch anything else (`src/common/**` contracts, `src/app/**`, `src/editor/**`,
`src/settings/**` belong to others). The settings checkbox and the tray wiring are done already.

## 4. Contracts (read only)

- `src/common/CaptureApi.h`: `CaptureOptions::arrowKeysMoveCursor` (default `true`), already
  passed by `src/app/TrayApp.cpp` from `AppSettings::arrowKeysMoveCursor`.
- `src/common/AppSettings.h` (for reference only).

## 5. Facts already gathered

- `src/capture/Capture.cpp:44` builds the `RegionSession` with `options.showMagnifier`; add the
  new option the same way (`RegionSession` ctor + getter in `CaptureOverlay.h`).
- `CaptureOverlay` (one frameless window per monitor) keeps `cursor_` in **physical** virtual
  desktop pixels, converts with `toPhysical()` / `toLogical()`, and handles Esc in
  `keyPressEvent` (`CaptureOverlay.cpp:318`). Mouse move updates `cursor_`, drag state, hover and
  the magnifier (`mouseMoveEvent`, line 296). The drag is limited to the monitor where it started.
- The process is Per-Monitor-V2 DPI aware, so Win32 `GetCursorPos` / `SetCursorPos` use physical
  pixels.

## 6. Steps (commit after each)

1. **Pure helper + test.** A small function (e.g. in a new `src/capture/CursorNudge.{h,cpp}`):
   given the current physical position, the key (Left/Right/Up/Down), the modifiers and the
   bounds (frozen virtual desktop rect), return the new position (1 px, Shift = 10 px, clamped
   inside the bounds; other keys = unchanged / not handled). New test `test_nudge`
   (`tests/capture/test_nudge.cpp`, registered in `tests/capture/CMakeLists.txt` with
   `aa_add_test`): each direction, Shift step, clamping at all four edges, non-arrow key ignored.
2. **Overlay.** When the option is on, arrow keys in `CaptureOverlay::keyPressEvent` (auto-repeat
   allowed) move the real OS cursor with `SetCursorPos` to the helper's result. Then update the
   overlay state from that position the same way a mouse move does (do not rely only on the
   system's synthetic `WM_MOUSEMOVE`: factor the body of `mouseMoveEvent` into a function taking
   a physical point and call it). Works when idle (hover highlight + magnifier follow) and while
   the left button is held (the selection grows/shrinks 1 px per press; the drag threshold logic
   stays). If the new position is on another monitor, the overlay of that monitor takes over as
   for a real mouse move (`setActiveOverlay`); the drag stays limited to its start monitor as
   today. When the option is off, arrow keys do nothing (as today). Esc / right-click unchanged.
   The selection size label and the magnifier coordinates must show the nudged values.

## 7. Acceptance

- `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test "test_nudge|test_hotkeys|test_snapping"`:
  0 warnings, all pass.
- Not testable headless: the real cursor move. Describe in the report what to check by hand.

## 8. Report

Max 15 lines: commits, test names pass/fail, manual checks to do, open issues, changes needed
outside your ownership.
