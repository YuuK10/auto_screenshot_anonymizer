/caveman

# M4 — Analysis integration (agent D). Starts after M1–M3 are merged.

Goal: connect the editor's Analyze action to the detection pipeline, non-blocking, through the
`AnalysisHandler` / `IEditorDocument` contract. Read `docs/PLAN.md` §3.11, §3.12, §7 M4.

Owned: `src/editor/analysis/**`, `src/detect/AnalysisWorker.h`, `src/detect/AnalysisWorker.cpp`,
`tests/editor/analysis/**`. Add your sources to the build through
`src/editor/analysis/CMakeLists.txt` (a library `aa_analysis`). The orchestrator links it into
the app and calls your `installAnalysisHandler()` in `src/app/main.cpp` (report the exact
function name and header).
Build wiring (prepared by the orchestrator): the root `CMakeLists.txt` adds
`src/editor/analysis` (after `src/editor`) when its `CMakeLists.txt` exists, and
`tests/CMakeLists.txt` adds `tests/editor/analysis` the same way. `src/detect/CMakeLists.txt` is
NOT yours: compile `src/detect/AnalysisWorker.cpp` inside `aa_analysis`
(`${PROJECT_SOURCE_DIR}/src/detect/AnalysisWorker.cpp`). Register the test with the
`aa_add_test(test_analysis SOURCES ... LIBS aa_analysis ...)` helper.
Contracts: `EditorApi.h` (`AnalysisHandler`, `IEditorDocument`), `DetectApi.h` (`detect`,
`finalizeBoxes`, `CancelToken`, `detectOptionsFrom`), `AppSettings.h`.

Steps (commit after each):
1. `AnalysisWorker`: runs `detect()` on a QThread (or QtConcurrent) with a snapshot of
   `baseImage()` and the `baseGeneration()` at start. Forwards progress to the GUI thread.
   One analysis at a time per document; a second start while running is ignored.
2. Handler: `start` reads `AppSettings::load()`, builds options with `detectOptionsFrom`, shows
   the progress (`setAnalysisProgress(true, -1, stage text)`), runs the worker. `cancel` and
   `closing` cancel the token; after `closing` the document pointer is never used again.
3. Results: if the generation is unchanged, `finalizeBoxes(boxes, padding, w, h)` then
   `addRedactions` (style, pixelSize, boxColor from settings; category/text/source/reason from
   the box) with undo text "AI analysis (N regions)", and a status message with the count
   (or "No sensitive information detected"). If the generation changed: discard and ask
   "The image changed during the analysis. Run it again?" (re-run on Yes).
4. Errors: when `Detection::error` is set (Ollama unreachable, model missing), `detect()` has
   already returned the OCR + rules boxes in `Detection::boxes` (behaviour of the M3 port).
   Show a message box with the error and a "Use OCR + rules results" button that adds those
   boxes (step 3 path, same generation check) without re-running; "Cancel" adds nothing.
   If `Detection::cancelled` is set, add nothing and clear the progress. Warnings go to the
   status bar.
   Note: `ollamaModels()` blocks; never call it on the GUI thread.

Tests (`test_analysis`, offscreen): a fake `IEditorDocument` + a fake detect function
(inject it through your own seam) verify: results added once; generation change discards;
cancel stops without adding; closing during a run is safe.

Acceptance: `tools/build.ps1 -Test "test_analysis"` passes and the app builds.
