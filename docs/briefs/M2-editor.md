/caveman

# M2 — Editor module (agent B)

Goal: the screenshot editor window, implementing `src/common/EditorApi.h` completely.
Read `docs/PLAN.md` §3.7 to §3.14, §7 M2, §9.

Owned: `src/editor/**` EXCEPT `src/editor/analysis/**` (reserved for M4), and `tests/editor/**`.
Replace `src/editor/EditorStub.cpp`.
Contracts: `src/common/EditorApi.h`; `Models.h` (`RedactionSpec`, `RedactionStyle`);
`AppSettings.h` (editor defaults, output settings, `closeEditorAfterCopyOrSave`);
`DetectApi.h` (`aa::pixelateRect` for pixelate rendering: a stub now, the real one arrives with
M3; just call it).
Tests: add `tests/editor/CMakeLists.txt` using `aa_add_test(<name> SOURCES ... LIBS aa_editor)`.
Tests run on the offscreen platform (set by `aa_add_test`).

Steps (commit after each):
1. Canvas. `EditorWindow` (QMainWindow, WA_DeleteOnClose) with QGraphicsView/Scene; base image
   as a pixmap item below everything. Zoom (Ctrl+wheel, Fit, 100 %), pan (Space+drag or middle
   button). Toolbar tools: Select, Frame (outline rectangle), Rectangle (filled), Ellipse, Line,
   Arrow, Pen (freehand), Text, Redaction, Crop. Items are selectable and movable, with resize
   handles (corners/edges; endpoints for line and arrow), Delete key, z-order (bring forward /
   send backward), copy/paste of selected items inside the editor.
2. Properties bar, bound to the selected item or to the active tool's defaults (initialised
   from AppSettings): stroke color, fill color, width, arrow heads (none/end/both), font
   family/size/bold, optional text background color, redaction style (pixelate/solid) + pixel
   size + color. Text item: inline editing (QGraphicsTextItem), Esc ends editing.
3. Undo/redo with QUndoStack for add, delete, move, resize, property change, z-order.
   Ctrl+Z / Ctrl+Y.
4. RedactionItem renders from the BASE IMAGE pixels under its rectangle (pixelate through
   `aa::pixelateRect` on a copy of that base region) or as a solid fill. Items created from
   detection (`RedactionSpec.source` = ai or rules) show an editor-only dashed tinted outline and
   a tooltip: category, masked text (first 2 characters then `*`), reason. Editor-only
   decorations never appear in exports.
5. Image operations, all undoable, each incrementing `baseGeneration()` (also on undo/redo):
   Crop tool (drag a rectangle, Enter applies, Esc cancels; items translated); Scale dialog
   (%, width/height, aspect lock; item geometry scaled, line widths kept); Expand canvas dialog
   (top/right/bottom/left margins + color; items translated).
6. Output. Copy button + Ctrl+Shift+C: QMimeData with the image AND "PNG" bytes. Quick save
   Ctrl+S to `saveFolder` with `filenamePattern` tokens {yyyy} {MM} {dd} {HH} {mm} {ss}
   (append _1, _2... if the file exists; create the folder). Save as Ctrl+Shift+S (PNG/JPG,
   JPG quality from settings, default format from settings). Export renders the scene at 1:1
   without selection handles or editor-only decorations. Honour `closeEditorAfterCopyOrSave`.
   Dropping an image file onto the editor opens it in a NEW editor.
7. IEditorDocument and analysis hook. Each EditorWindow implements `IEditorDocument`.
   "Analyze" toolbar button calls the handler's `start` (button disabled when no handler is
   set). Status-bar progress bar with a Cancel button driven by `setAnalysisProgress`; Cancel
   calls `cancel`. `closing` is called when the window closes. `addRedactions` adds all specs in
   ONE undo macro. `EditorOptions::autoAnalyze` calls `start` once the window is shown.
   `openEditorCount()` tracks open windows.

Tests (`test_editor`): undo/redo of add/move/delete; crop translates items and bumps the
generation; scale and expand; `addRedactions` is one undo step; export excludes editor-only
decorations (pixel comparison); filename pattern expansion.

Acceptance: `tools/build.ps1 -Test "test_editor"` passes and the app builds. Do not drive the UI.
