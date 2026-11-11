/caveman

# T1-tight-boxes — fit redaction boxes to the text pixels

## 1. Goal

Detected redaction boxes (rules and above all AI) are too big: on tightly spaced text they cover
the neighbouring lines and labels. Make every detected box fit the real text pixels ("ink") of the
image, with padding that stops before other text, without ever uncovering a sensitive character.
Read only `docs/PLAN.md` §3.11, §3.15, §9 and §10 "History" rows for M3 and V1-fixes.

## 2. Branch

First, in your worktree, run `git merge --ff-only <TIP>` (the orchestrator's branch
`claude/redaction-box-placement-a04280`, which holds the contract changes below).

## 3. Owned files

- `src/detect/**`, `tests/detect/**` (new test files + `tests/detect/CMakeLists.txt`)
- `src/editor/analysis/**`, `tests/editor/analysis/**`
- `src/settings/**`, `tests/settings/**`
- `python/compare_detection.py`

Do NOT touch: `src/common/**` (contracts, already changed for you), root `CMakeLists.txt`,
`tests/CMakeLists.txt`, `tests/golden/**`, `python/auto_anonymizer/**`, `docs/**`, `src/editor/`
outside `analysis/`. Need a change there: stop that part and report it.

## 4. Contracts (already in place, read them)

- `src/common/Models.h`: `Word::charCenters` (x center of each code point of `Word::text`, image
  coordinates, from the CTC columns; empty = unknown).
- `src/common/AppSettings.h`: `bool tightBoxes = true` (INI key `detection/tightBoxes`, load/save
  done in `src/common/AppSettings.cpp`).
- `src/common/DetectApi.h`: `DetectOptions::tightBoxes` (filled by `detectOptionsFrom`), and the
  new overload `finalizeBoxes(const QVector<Box>& boxes, int padding, const QImage& image)`
  (declared, you implement it in `src/detect/`).

## 5. Facts already gathered (do not re-investigate)

- Why boxes are big: (a) DBNet line boxes are unclipped (ratio 1.6): line box ~23 px tall for a
  ~29 px line pitch in `samples/*.png` (see `tests/golden/ocr_*.json`), and the word boxes reuse
  the full line-crop height; then `padding` (default 4) is added on every side; (b) inside a word,
  `spanToBoxCp` (`src/detect/TextHelpers.cpp`) places partial-word edges by character-count ratio,
  1–2 characters off with proportional fonts (e.g. `SESSIONID=8f3a…;` is one OCR word);
  (c) AI: fuzzy spans, whole-line fallback when the text is not found, and `box_2d` regions in the
  model's coarse 0–1000 coordinates (`mapModelAnswer`, `src/detect/TextHelpers.cpp`).
- Per-character CTC columns already exist in `src/detect/OcrEngine.cpp`: `WordInfo::wordCols`
  (`wordInfo()` ~line 498), used by `wordBoxes()` / `calcBox()` (~lines 594–800) with
  `avgColWidth` to build word boxes in crop coordinates; words are attached to `OcrLine` around
  line 1036. Line crops are axis-aligned in screenshots in practice; map crop x to image x the same
  way the word box corners are mapped.
- `AnalysisController::applyBoxes` (`src/editor/analysis/AnalysisController.cpp` ~line 186) calls
  `finalizeBoxes(enabled, st.padding, W, H)`. `Session` keeps `settings` and `imageSize` but not
  the image; the snapshot lives in the worker (`src/detect/AnalysisWorker.*`).
- Settings dialog Detection tab: padding spin box at `src/settings/SettingsDialog.cpp` ~line 336.
- Parity: `python/compare_detection.py` runs `AutoAnonymizer.exe --detect-json <img> --no-ai` with
  an empty `APPDATA` (defaults). With `tightBoxes` defaulting to true it must pass `--no-tight`.
- Golden tests in `tests/detect/` compare with Python output: they must keep using the untouched
  pipeline (`tightBoxes = false`, or functions that do not refine).

## 6. Design (follow it; adjust details if a test proves a detail wrong)

Security rule above everything: a refined box must still cover every ink pixel of the matched
characters. When unsure, move an edge OUTWARD (cover a whole extra glyph), never inward. When the
background cannot be estimated reliably, keep the unrefined box.

1. **CTC character centers.** In `OcrEngine.cpp`, fill `Word::charCenters` for every word (one
   value per code point of the word text, image coordinates). Do not change `Word::x0..y1` or any
   value compared by the OCR golden tests. `lineToJson` may stay unchanged.
2. **Better span estimate.** New `spanToBoxTight` (or an option of `spanToBoxCp`): when
   `charCenters` is complete, a partial-word edge between characters i-1 and i is the midpoint of
   their centers (first/last character edges = word `x0`/`x1`). Otherwise fall back to the ratio.
   Keep `spanToBox`/`spanToBoxCp` behaviour unchanged for the golden tests.
3. **Ink snapping** (new file e.g. `src/detect/Refine.cpp`, internal header in `DetectInternal.h`
   or a new internal header), applied in `detect()` only when `options.tightBoxes`:
   - Per OCR line: estimate the background color = dominant color (quantized histogram) of the
     line box area; reliable only if it covers a clear majority of the pixels (e.g. ≥ 50 %). Ink =
     pixels whose max channel difference to the background exceeds a low threshold (include
     anti-aliased edges, ~ 24–40 / 255; pick by test).
   - Vertical: the line's ink rows inside the line box give `inkTop`/`inkBottom` for the WHOLE
     line (all boxes of a line share it: ascenders, descenders, accents stay covered).
   - Horizontal: column ink projection on the line band; runs of ink columns = glyph clusters.
     Snap each estimated edge to the gap between clusters: if the edge falls inside a cluster,
     extend outward to cover that cluster; if it falls in a gap, move it to the edge of the
     nearest ink inside the span. Tolerance about half an average character width.
   - Result box = tight ink extent (no padding: padding comes in step 5). If the span contains no
     ink at all, keep the estimated box.
   - Use this for rule boxes, AI findings, propagated repeated values and the whole-line fallback
     (which becomes the line's ink extent).
4. **AI regions (`box_2d`).** When tight: if the region overlaps OCR words (word box center inside
   the region, or ≥ 50 % of the word area inside), replace it by the refined union of those words;
   otherwise shrink it to the non-background content inside the region (same background test on
   the region border). Never grow it beyond the region except to finish a glyph cut by its edge.
5. **Padding that stops before other ink.** Implement the new `finalizeBoxes(boxes, padding,
   image)`: grow each side 1 px at a time up to `padding`; stop a side before a strip that
   contains strong ink (higher threshold than step 3, so faint anti-aliasing of the box's own
   glyphs does not stop it at 0) not already inside the box; clamp to the image; then
   `mergeBoxes`. In `AnalysisController`, call it when `st.tightBoxes` (keep the
   old call otherwise); keep the image needed (e.g. store the snapshot `QImage` in `Session`, it
   is implicitly shared).
6. **CLI + parity + settings.** `--detect-json` accepts `--no-tight` (sets `tightBoxes = false`);
   update the usage string. `python/compare_detection.py` passes `--no-tight`. Settings dialog
   Detection tab: checkbox "Fit boxes tightly to the text" (tooltip: snaps detected boxes to the
   text pixels; padding stops before other text) next to the padding field, loaded/saved with
   `tightBoxes`.

## 7. Ordered steps (commit after each)

1. CTC `charCenters` + `spanToBoxTight`, unit test that the centers are filled, increasing and
   inside the word box on `samples/http_request.png`.
2. Ink snapping + region snapping in `detect()`; new test `test_tight_boxes` (synthetic images
   drawn with QPainter: 3 text lines with small line gap, label + value on one line, proportional
   font; dark-on-light and light-on-dark). Checks: refined box covers every ink pixel of the value
   glyphs; it covers no ink pixel of the line above/below nor of the label; unreliable background
   (gradient) keeps the original box. Also check on `samples/http_request.png` and
   `samples/contact_card.png` (OCR + rules) that every refined box is inside its old box and that
   boxes of adjacent lines no longer overlap vertically.
3. `finalizeBoxes(boxes, padding, image)` + `AnalysisController` wiring + tests (padding stops
   before neighbour ink; `tightBoxes = false` gives exactly the old result).
4. CLI `--no-tight`, `compare_detection.py`, settings checkbox + `test_settings` case.

## 8. Acceptance

- `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .` : 0 warnings, every test
  passes (15 existing + new ones). After adding a test in a CMake file, run once with
  `-Reconfigure` and check the test count went up.
- `py -3.13 python/compare_detection.py` prints PARITY OK.
- `build/default/bin/AutoAnonymizer.exe --detect-json samples/http_request.png --no-ai` (tight)
  vs `... --no-ai --no-tight`: report in one line per sample the mean box height before/after.
- Memory: if linking fails with LNK1102, set `$env:CMAKE_BUILD_PARALLEL_LEVEL='4'` first.

## 9. Report

At most 15 lines: commits per step, test names pass/fail, the box-height numbers, open issues,
changes needed outside your ownership. No code, no narration.
