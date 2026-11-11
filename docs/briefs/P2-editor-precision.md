/caveman

# P2-editor-precision — arrow-key cursor nudge and magnifier while drawing in the editor

## 1. Goal

In the editor, while a drawing tool is active: (a) the arrow keys move the cursor by exactly one
**image** pixel (Shift+arrow: 10 image pixels), before pressing the button or during the drag;
(b) a magnifier loupe like the capture overlay's follows the cursor. Both are switched by
settings. Read `docs/PLAN.md` §3.7, §3.8, §3.18 and §7 M2 only.

## 2. Start

First, in your worktree, run `git merge --ff-only <contract commit>` (given in the prompt).
Your branch = your worktree branch.

## 3. Ownership

You own: `src/editor/**` except `src/editor/analysis/**`, and `tests/editor/test_editor.cpp`,
`tests/editor/CMakeLists.txt`. Do not touch anything else (`src/common/**`, `src/capture/**`,
`src/settings/**`, `src/ui/**`, `src/app/**`). Settings checkboxes are done already.

## 4. Contracts (read only)

- `src/common/AppSettings.h`: `arrowKeysMoveCursor` (default `true`) and `editorMagnifier`
  (default `true`). `EditorWindow` already holds an `AppSettings settings_` (loaded in
  `src/editor/EditorApi.cpp`); `EditorView` reaches the window through `window_`.

## 5. Facts already gathered

- `src/editor/EditorView.cpp`: tools `Frame, Rectangle, Ellipse, Line, Arrow, Pen, Redaction`
  create items (`Mode::Create`, `mouseMoveEvent` line 213 updates `creating_` from the scene
  point); `Crop` uses `Mode::Crop`; handle drags use `Mode::Resize`; Space = pan
  (`spaceDown_`, `Mode::Pan`). `keyPressEvent` (line 329) handles Space and crop Enter/Esc;
  `textEditing()` must keep all keys for the text item.
- Loupe reference look (read only, do not edit): `CaptureOverlay::drawMagnifier` in
  `src/capture/CaptureOverlay.cpp:235` (nearest-neighbour zoom, crosshair, centre-pixel cell,
  accent frame, dark text box with coordinates and, while dragging, `w × h`). Use the theme's
  accent if `src/ui/Theme.h` offers one, else the same constant.
- Export renders the scene: anything drawn as a scene item would be exported. The loupe must be
  drawn in viewport coordinates (e.g. `drawForeground` with the painter reset to the viewport
  transform, or a child widget) and never appear in copy/save output.
- Tests run under `QT_QPA_PLATFORM=minimal:enable_fonts`; the real OS cursor cannot be relied on
  there, so keep the logic testable without it.

## 6. Steps (commit after each)

1. **Arrow-key nudge.** "Drawing tools" = Frame, Rectangle, Ellipse, Line, Arrow, Pen,
   Redaction, Crop; also any handle drag (`Mode::Resize`). When `arrowKeysMoveCursor` is on, a
   drawing tool is active (or a handle drag runs), no text is being edited and Space-pan is not
   active: an arrow key (auto-repeat allowed) moves a scene cursor position by 1 image pixel
   (Shift: 10), starting from the current cursor's scene position rounded to whole image pixels,
   clamped to the image rect. Apply it exactly as a mouse move to that scene point (factor the
   body of `mouseMoveEvent` into a function taking a scene point; the creating item / crop rect /
   handle follows), then move the OS cursor (`QCursor::setPos`) to the matching screen position
   so a following press or release happens there. At zoom below 100 % one image pixel is less
   than one screen pixel: the scene point is the truth, so a press/release that comes while the
   OS cursor still sits where the nudge put it must use the nudged scene point, not the rounded
   screen position; any real mouse move away from it ends the nudge. Scroll the view if the
   point leaves the viewport (`ensureVisible`). Arrow keys keep their current behaviour with the
   Select/Text tools and when the setting is off.
   Tests in `test_editor.cpp`: with a drawing tool and the mouse pressed (send events to the
   viewport), arrow keys change the created rectangle / line end / crop rect by exactly 1 image
   pixel, Shift by 10, at 100 % and at 200 % zoom; setting off = no change; clamping at the image
   edge.
2. **Editor magnifier.** When `editorMagnifier` is on and a drawing tool is active (list above,
   including handle drags), show a loupe near the cursor while it is over the viewport (hover and
   drag; also after an arrow-key nudge): about 15 × 15 image pixels around the cursor's image
   pixel, magnified ~8× with nearest-neighbour sampling, rendered from the scene (base image +
   annotations, as the user sees them, without the loupe itself), crosshair + centre cell,
   coordinates in image pixels, and `w × h` in image pixels while creating / cropping. Place it
   bottom-right of the cursor and flip it to stay inside the viewport. Hide it with the
   Select/Text tools, during Space-pan, when the cursor leaves the view and when the setting is
   off. Repaint only the old and new loupe areas (performance on large images).
   Tests: loupe visible/hidden per tool and setting; exported/copied image identical with the
   loupe shown or not; coordinates text matches the image pixel at 100 % and 200 % zoom.

## 7. Acceptance

- `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test test_editor`: 0 warnings, all
  pass (existing cases too).
- Report what must be checked by hand in the real app (real cursor move, loupe look).

## 8. Report

Max 15 lines: commits, test names pass/fail, manual checks to do, open issues, changes needed
outside your ownership.
