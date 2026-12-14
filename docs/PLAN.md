# Auto Anonymizer Screenshot App — Project Plan and Decision Record

This document is the single source of truth for turning the existing Python CLI into a native
Windows screenshot application. It records every requirement, every decision taken with the
user (with the reasoning and rejected alternatives), the environment state, the architecture, the
milestones and the verification steps. A new session must be able to continue the work from this
file alone.

- Plan written: 2026-11-10
- Branch where this was planned: `claude/ai-screenshot-app-0502e3`
- Status: **planning finished and approved by the user. No implementation started yet.**
  See [§10 Progress log](#10-progress-log) and keep it updated.

---

## 1. Original request (user's words, summarised faithfully)

Turn the working anonymizer script into a real AI-powered screenshot app:

1. Pressing **PrintScreen** lets the user select an area of the screen (like Greenshot).
2. A window opens with basic editing features: **resize, blur, draw a frame or a rectangle with a
   choice of color, draw lines, draw arrows, write text**.
3. The **exact same OCR + AI sensitive-data analysis** as the script is available in the app:
   triggered by a **button** in the screenshot window, or **automatically after each capture** if
   enabled in the settings.
4. The user can **copy the image to the clipboard** with a button, or **save it to disk**.
5. While the app runs (ready to take screenshots), a **system tray icon** is present. The user
   closes the app from that tray icon.

---

## 2. Existing code (starting point)

Repository root contains a working Python CLI (commit `d79353f Add screenshot auto-anonymizer`):

| File | Role | Lines |
|---|---|---|
| `anonymize.py` | CLI entry point (argparse, input/output, calls pipeline) | 173 |
| `auto_anonymizer/config.py` | Defaults + env vars + `SENSITIVE_CATEGORIES` list | 35 |
| `auto_anonymizer/models.py` | `Box` (x0,y0,x1,y1, category, text, source, reason, enabled; `normalized`, `padded`, `area`, `overlaps`, `contains_point`), `Word`, `OcrLine` | 64 |
| `auto_anonymizer/ocr.py` | RapidOCR wrapper: 24 px border (filled with pixel (0,0) color), `return_word_box=True`, line sort `(round(y0/8), x0)`, `_word_spans`, `span_to_box` (char-ratio interpolation inside word boxes) | 102 |
| `auto_anonymizer/rules.py` | 12 regex rules (email, JWT, bearer/basic/token, key=value secrets, `*_TOKEN=`, known key formats, PEM private key, Cookie/Set-Cookie, Belgian national number, IBAN, card number, phone with 9–15 digits check, IPv4) | 51 |
| `auto_anonymizer/detect.py` | Prompt (`_GUIDE`), JSON schema, `_parse_json`, `_norm_category`, `_find_spans` (exact → whitespace-insensitive → difflib fuzzy ≥ 0.7), repeated-value propagation (≥ 4 chars), AI regions in 0–1000 normalized `[y0,x0,y1,x1]`, 2 attempts on invalid JSON | 276 |
| `auto_anonymizer/redact.py` | `merge_boxes` / `_same_spot` (≥ 80 % overlap or same row ≥ 70 % vertical overlap), pixelate (BOX downscale + NEAREST upscale), solid box | 80 |
| `auto_anonymizer/providers/` | `VisionProvider` base, registry, `OllamaProvider` (`/api/chat`, `format`=schema, temperature 0, `num_ctx` 32768, `think` flag, `keep_alive` 5m, streaming when verbose) | 145 |
| `auto_anonymizer/preview.py` | Tkinter review window (toggle/draw/delete boxes, Space preview) | 171 |
| `auto_anonymizer/image_io.py` | Load file/clipboard, save file/clipboard (pywin32) | 65 |
| `samples/` | Synthetic test screenshots + `make_samples.py` | — |

Defaults (from `config.py`): provider `ollama`, model `gemma4:e4b`, host `http://localhost:11434`,
mode `pixelate`, pixel size 12, box color `black`, padding 4, max side 1600, timeout 600 s.

These Python files are the **functional specification** for the C++ port (§7 M3).

---

## 3. Decisions (all confirmed by the user)

### 3.1 Technology stack — **C++ with Qt 6**, not Python

Discussion that led to it:

- First proposal was Python + PySide6 (reuse pipeline as is). The user asked whether it is good for
  extensibility, performance and customization, and whether it can be a portable exe.
  Answer given: yes to all three, but a Python build is 150–250 MB, uses 150–250 MB RAM idle and
  starts in 2–3 s. Single exe possible with Nuitka `--onefile` (with `--onefile-tempdir-spec` to
  unpack once) or PyInstaller.
- The user then asked whether a C++ app would be better to get a smaller portable exe.
  Comparison given:

  | Option | Size | Idle RAM | Startup |
  |---|---|---|---|
  | Python + PySide6 + RapidOCR (Nuitka) | 150–250 MB | 150–250 MB | 2–3 s |
  | C++ Qt 6 + ONNX Runtime + RapidOCR models | 45–70 MB | 30–50 MB | < 0.5 s |
  | C++ Qt 6 + Windows built-in OCR | 20–25 MB | 20–40 MB | < 0.5 s |

  Key points: the size gain comes from dropping Python/numpy/PySide; ONNX Runtime + models weigh
  the same in both. The hard part of the port is OCR (DBNet post-processing, CTC decoding, word
  boxes), which `rapidocr` hides. Prompt iteration is slower in C++. The Python plugin system
  (`--provider-module`) is lost.
- **User choice: C++ Qt 6 + ONNX Runtime + same RapidOCR models** (same OCR quality as today).
  Windows built-in OCR (`Windows.Media.Ocr`) is **not** in scope; it may be added later as an
  optional lightweight engine.

### 3.2 Packaging — **single portable `.exe`**

- Audience: **personal / internal use** (no public distribution). Therefore **static Qt** linking
  is fine (LGPL relink obligation only matters on distribution).
- No installer. Settings in `%APPDATA%\AutoAnonymizer\settings.ini`.

### 3.3 Platform — **Windows only** (Windows 11 Home is the dev machine)

Allows Win32-specific code: low-level keyboard hook, window snapping, DWM bounds, HKCU Run key.

### 3.4 AI backends

- **Local Ollama** (as today, default model `gemma4:e4b`).
- **OCR + regex rules only** mode (no AI) selectable in settings.
- Not in scope: OpenAI-compatible endpoints, Claude API.

### 3.5 PrintScreen handling — **low-level keyboard hook + configurable hotkeys**

Windows 11 maps PrtSc to the Snipping Tool by default. The app installs `WH_KEYBOARD_LL`, swallows
the key while running (no need to change the Windows setting), and hotkeys are rebindable in the
settings. Defaults: `PrtSc` = region, `Ctrl+PrtSc` = full screen (monitor under cursor),
`Shift+PrtSc` = all monitors.

### 3.6 Capture modes

- Region drag-select (always).
- **Window snapping on hover** (Greenshot-like: highlight window/control under cursor, click = capture it).
- **Full screen** (current monitor) and **all monitors** (whole virtual desktop) — tray menu + hotkeys.
- **Magnifier loupe + crosshair + pixel coordinates / selection size** during selection.
- Not requested: repeat last region, delayed capture.

### 3.7 Editor model — **editable objects + undo/redo**

Every annotation stays a selectable object (move, resize, recolor, delete, z-order) until export.
Flattening happens only on copy/save. `QUndoStack` for everything (including crop/scale/expand).

### 3.8 Editor tools

- Frame (outline rectangle), filled rectangle, **ellipse**, line, arrow, **freehand pen**, text,
  redaction ("blur").
- Color choice for strokes/fills; line width; font for text.
- Not requested: highlighter, numbered steps.

### 3.9 "Resize" means all three

- **Crop**, **scale image** (%, or width/height with aspect lock), **expand canvas** (add margins
  with a color).

### 3.10 Redaction ("blur") styles

- **Pixelate** and **solid box** (color). **No gaussian blur** (weak blur on text can be partly
  reversible).

### 3.11 AI results handling — **added as normal redaction objects**

Each detection becomes a regular redaction object tagged `ai` or `rules`, with tooltip (category,
masked text, reason). The user can delete/resize/move it like a manual one. All results of one
analysis are added in one undo macro (since 2026-11-12, two macros when the AI runs: §3.22). An editor-only visual marker (e.g. dashed tinted outline)
distinguishes them; it is never exported.

### 3.12 Analysis while editing — **non-blocking**

Progress bar with stage text and **Cancel**; the user keeps editing. If the base image geometry
changed during analysis (crop/scale/expand), discard results and offer to re-run.

### 3.13 Saving and I/O

- **Quick save** (Ctrl+S) to a configured folder with a filename pattern (default
  `{yyyy}-{MM}-{dd}_{HH}-{mm}-{ss}`), no dialog; **Save as** (Ctrl+Shift+S) opens a dialog.
- Formats: **PNG** (default) and **JPG** (quality setting).
- **WebP** (decided with the user on 2026-11-10, after M5): open `.webp` files (Open image, drag &
  drop) and *Save as* lossless WebP, through vcpkg `qtimageformats[webp]` (static plugin imported
  in `src/app/CMakeLists.txt`). Quick save keeps PNG/JPG (the `defaultFormat` setting is unchanged).
- **Copy** to clipboard button (Ctrl+C on canvas with nothing selected, or button).
- **Open existing image** (tray menu + drag & drop into editor) and **Edit clipboard image** (tray menu).
- Not requested: project file format for re-editing later.

### 3.14 Window behaviour

- Editor **stays open after copy/save**; a setting "close editor after copy/save" exists.
- **Multiple editor windows** at once (each capture opens a new one).
- **English UI** only.
- **Start with Windows** option (HKCU `Software\Microsoft\Windows\CurrentVersion\Run`).
- Single instance (second launch signals the running one and exits).
- **Tray windows never block the rest of the app** (bug reported by the user on 2026-11-12: a
  capture taken while Settings was open froze the overlay until Esc). Settings and About are
  **non-modal** single-instance windows (`showSettingsDialog` in `src/common/SettingsApi.h`; a
  second request brings the open window forward). Never open a tray-level window with `exec()`
  or a static `QMessageBox`/`QFileDialog` helper while a capture may start: Qt then blocks input
  to every other window, the capture overlay included.
- **Every other dialog blocks only its own window** (user request 2026-11-12, before merging the
  fix above into `main`): Scale, Expand canvas (and its margin color), Save as, save errors,
  analysis questions/errors, the color pickers ("Custom color..." in the editor and in Settings),
  the Settings folder picker and the tray *Open image...* are `Qt::WindowModal`, through the
  helpers in `src/ui/Dialogs.h` (`execWindowModal`, `showWarning`, `pickColor`,
  `pickExistingDirectory`, `pickOpenFileName`, `pickSaveFileName`). Tray dialogs have no window:
  they are owned by an invisible window (`TrayApp::dialogOwner()`), so they block only that one.

### 3.15 Settings dialog must expose

- General: start with Windows, close after copy/save, auto-analyze after capture.
- Hotkeys: region / full screen / all monitors.
- Output: quick-save folder, filename pattern, default format, JPG quality.
- Editor defaults: colors, line width, font, default redaction style.
- Detection:
  - mode (Ollama / OCR + rules only), Ollama host, model (combo filled from `GET /api/tags`),
    thinking on/off, timeout, max side;
  - **categories to detect** (checkbox per entry of `SENSITIVE_CATEGORIES`; unchecked categories
    are removed from the prompt and filtered from results);
  - **padding, pixel size, box color**;
  - **custom regex rules** (table: pattern, category, group; with a live test field).

### 3.16 Existing Python code — **keep as reference + test oracle**

Move it to `python/` unchanged in behaviour. A script compares C++ vs Python detections on
`samples/`.

### 3.17 Toolchain — **Claude installs it, but documents everything**

The user's exact requirement: *"You install it, but you also keep a list of everything you
installed in the documentation and give all the commands needed to uninstall those tools."*
→ `docs/TOOLCHAIN.md` must list every installed item (name, winget id or source, exact version,
install path, approx disk size, environment variables or PATH changes) and the exact uninstall
command for each, updated **at the moment of each install**.

Important: the user interrupted the first install attempt to have this document written first.
Before running any install command, tell the user which command will run (Build Tools needs a UAC
prompt they must accept).

### 3.18 UI redesign (decided with the user on 2026-11-11)

Request: a more professional look, with proper icons, a second toolbar that shows only the
settings of the selected tool, every tool reachable even in a small window, drop-down lists where
they help (font, Ollama model...) and visible spin box arrows, especially in dark mode.
Choices made by the user (all four were the recommended options):

- **Layout: vertical tool rail.** Drawing tools in an icon column on the left (Select | Frame,
  Filled rectangle, Ellipse, Line, Arrow, Pen, Text | Redact, Crop; one-letter shortcuts V R F E L
  A P T O C). Top: an actions bar (Copy, Save ▾ (Save / Save as), Undo, Redo, Scale, Expand, Bring
  forward, Send backward, Delete, then Analyze ▾ on the right) and below it the **contextual
  properties bar** (only the groups the current tool or selection uses; a hint when nothing
  applies; Apply / Cancel for crop). Zoom moved to an editable drop-down in the status bar (Fit,
  25-400 %). When the window is narrow, the labels of Copy / Save / Analyze disappear first, then
  Qt's toolbar overflow button (drawn as "⋯") holds the remaining actions.
- **Theme: follows Windows light/dark, with the app's own palette** (Fusion + `AppStyle` proxy
  style, `src/ui/`). Neutrals = blue-grey slate of the app icon's pixel block, single accent = the
  icon's blue, used only for what is active (current tool, focus, Analyze, OK, checked boxes).
  The active tool gets the icon's viewfinder corners as its marker. Spin box and combo arrows are
  drawn by the style as theme-colored chevrons on 20-24 px wide buttons (style sheets cannot
  recolor them without image files: checked in `qstylesheetstyle.cpp`).
- **Labels: icon + text for the main actions** (Copy, Save, Analyze), icon only with tooltips
  (name + shortcut) everywhere else.
- **Ollama model drop-down in the settings and in the editor.** Settings: a non-editable list of
  the installed models (the stored model stays in the list even if not installed). Editor: the
  Analyze ▾ menu runs the analysis with the settings default, another installed model, or
  "OCR + rules only"; the choice holds for that editor window only (contract
  `AnalysisChoice` / `IEditorDocument::analysisChoice()` in `src/common/EditorApi.h`).
- Other drop-downs: color buttons open a preset palette (16 colors, "None" where transparency
  makes sense, "Custom color..."); font with previews (`QFontComboBox`, editor and settings);
  font size presets (editable); arrow heads and redaction style with icons.
- Icons are drawn in code (`src/ui/Icons.cpp`, 24-unit grid, round 1.8-unit strokes): no icon
  font or SVG module, sharp at any DPI, recolored live by the theme. Tray menu entries and the
  settings tabs got icons too.
- Dev tool `ui_preview` (`tools/ui_preview/`) renders the editor and the settings in both themes
  to PNG files: `build/default/bin/ui_preview.exe samples/contact_card.png <folder>`.

### 3.19 Tight redaction boxes (decided with the user on 2026-11-11)

Problem reported by the user: detected boxes, above all the AI ones, are too big and cover
neighbouring text when lines are close. Causes found: DBNet line boxes are unclipped (≈ 23 px tall
for a ≈ 29 px line pitch) and word boxes reuse that height, then `padding` is added on every side;
partial-word edges are placed by character-count ratio (1–2 characters off with proportional
fonts); AI fuzzy spans, whole-line fallback and coarse `box_2d` regions. A second AI call for
coordinates was rejected (the model only names the text; the error is in the text-to-pixel
mapping, and it would double the analysis time).
Plan approved by the user (package `T1-tight-boxes`, brief `docs/briefs/T1-tight-boxes.md`):

- Character positions from the recognizer's CTC columns (`Word::charCenters`, contract) instead of
  the character-count ratio.
- Ink snapping: background color per OCR line, ink mask, the whole line's ink rows give the box
  height, edges snapped to gaps between glyphs. Security rule: when unsure an edge moves outward
  (covers a whole extra glyph), never inward; unreliable background (gradient, photo) = old box.
- AI `box_2d` regions snap to the OCR words they overlap, else shrink to non-background content.
- Padding stops before other text (`finalizeBoxes(boxes, padding, image)`, contract).
- Setting `tightBoxes` (default on, Detection tab "Fit boxes tightly to the text"); CLI
  `--no-tight` keeps the Python-parity pipeline for `python/compare_detection.py` and the golden
  tests.

### 3.20 Precise placement (requested by the user on 2026-11-11)

Request: arrow keys move the cursor by one pixel during region capture and while drawing in the
editor (redaction, rectangle...), and the magnifier also appears while drawing in the editor. Both
can be switched off in the settings. Defaults chosen by the orchestrator (not asked):

- Settings (General tab): `arrowKeysMoveCursor` (INI `capture/arrowKeysMoveCursor`, default on)
  for both capture and editor; `editorMagnifier` (INI `editor/showMagnifier`, default on). The
  capture magnifier keeps its own `showMagnifier` setting.
- Step: 1 pixel, Shift+arrow 10 pixels. Capture: one physical screen pixel (`SetCursorPos`).
  Editor: one **image** pixel at any zoom; the scene point is the truth when zoom < 100 %.
- Editor "drawing tools" = Frame, Rectangle, Ellipse, Line, Arrow, Pen, Redaction, Crop and
  handle drags. Select/Text keep the arrow keys' current behaviour and show no loupe.
- Editor loupe: drawn in viewport coordinates from the scene (never exported), image-pixel
  coordinates and `w × h` while creating/cropping.

### 3.21 Resize cursors on handles (requested by the user on 2026-11-11)

With the Select tool, hovering a resize handle of a selected object shows a resize cursor:
diagonal double arrow on corners (`\` for top-left/bottom-right, `/` for top-right/bottom-left,
taken from where the corner is, so a mirrored box still gets the right one), vertical on the
top/bottom handles, horizontal on the left/right handles. Line/arrow end points get the resize
cursor closest to the line direction (orchestrator default, not asked). The cursor stays during
the handle drag. Implemented in `EditorView::updateCursor` / `handleAt` / `handleCursor`
(`src/editor/EditorView.cpp`); test `test_editor` case `resizeHandleCursors`.

### 3.22 OCR + rules results shown before the AI answers (requested by the user on 2026-11-12)

Request (user's words): "Upon automatic analysis, while the AI is thinking (which can take a long
time in local), I would like the OCR results to already show on the screenshot."
Interpretation and defaults chosen by the orchestrator (not asked):

- "OCR results" = the redaction boxes found by OCR + regex rules (what *OCR + rules only* mode
  gives). They are added as normal redaction objects (undo macro "OCR + rules (N regions)") as
  soon as the rules stage is done, while the progress bar keeps running for the AI. Status bar:
  "N regions found by OCR + rules. Waiting for the AI..." (no timeout, replaced by the final one).
- Applies to every analysis that runs the AI (Analyze button and auto-analyze). In OCR + rules
  mode nothing changes (the result is final at that point anyway).
- When the AI answers, only its own boxes are added (undo macro "AI analysis (N regions)"); an AI
  box whose padded rectangle lies inside an OCR + rules redaction is skipped. Overlapping AI and
  rule boxes are no longer merged into one object (coverage is the same). A rule box the user
  deleted meanwhile is not re-added.
- Cancel: the OCR + rules boxes already shown stay (status says so; Ctrl+Z removes them). Cancel
  before they are delivered: nothing is added (as before).
- AI error (Ollama down, model missing): the boxes already shown stay; an error message replaces
  the old "Use OCR + rules results / Cancel" question, which is kept only when nothing was shown.
- Image changed (crop/scale/expand) before the OCR + rules boxes arrive: they are not shown; at the
  end the usual re-run question appears. If it changed after they were shown, they stay (they
  follow the image like any object); the AI results are discarded and re-run is offered (a re-run
  adds the rule boxes again, same as pressing Analyze twice).
- Contract: `PartialResultCallback` + 5th parameter of `aa::detect` (`src/common/DetectApi.h`),
  called once before the AI stage; `AnalysisWorker::setPartialHandler`
  (`src/detect/AnalysisWorker.h`); logic in `AnalysisController::partialReady` / `applyAiBoxes`
  (`src/editor/analysis/AnalysisController.cpp`); tests `test_analysis` cases `earlyResults*` and
  `earlyRulesResultsShownBeforeAi`.

### 3.23 Values wrapped over several lines (decided with the user on 2026-11-12)

Problems reported by the user: (1) when the keyword `Bearer` is at the end of one line and the
token on the next one, the token is not detected; (2) a long secret wrapped over several lines
gets one box per line, and the AI sometimes misses one of the lines. Causes found in the code:
the rules run on one OCR line at a time (`runRules`); `mapModelAnswer` looks for the model's
text inside one line (fuzzy match needs 70 % of the value on that line) and its last fallback
covers only the given line; `mergeBoxes` never merges boxes of different rows.
Decisions (package `W1-wrapped-values`, done by the orchestrator alone, no agent):

- **Stacked lines**: line B is "stacked" under line A when it is the next text row of the same
  column (similar height, gap below 0.9 line height, horizontal overlap, B starts at most about
  4 characters to the right of A's start). A line "reaches the wrap edge" when its right end is
  within 2 characters of the widest line of its stacked chain.
- **Rules**: also run on each pair of stacked lines joined with a line break; such a match is
  kept only when it crosses the break (`Bearer⏎<token>`, `Cookie:⏎<value>`). A match that ends
  at the end of a line reaching the wrap edge continues into the leading run of token characters
  of the stacked line below (a whole line for `cookie`), repeated up to 15 lines. Conditions,
  found on the real samples (the contact card's e-mail continued into the birth date below it,
  the terminal's GitHub token into the `jdoe` of the next prompt): only the token-like
  categories `auth_token`, `cookie`, `other` continue; the part on the cut line has at least 8
  characters; the run must be followed by a space, the end of the line or a delimiter
  (`" ' , ; & ) ] } >`), never by `:` (next header name) or `@`. The joined-pair matches skip
  the fixed-format categories `phone`, `ip_address`, `national_id`, `bank_account` (false
  positives in number tables). AI single-line hits continue the same way (the model often
  copies only the first line's part).
- **AI**: findings get an optional `end_line_id` (JSON schema + one prompt sentence: a wrapped
  value = one finding with the first and last line ids and the whole value). The user's idea:
  the ids give the range. Because small models get ids wrong, the range is used only when its
  lines are stacked, at most 15 lines, and the joined text of the range contains the value
  (exact, whitespace-insensitive, or fuzzy >= 70 %). Without a usable range, the value is
  searched across the stacked lines around `line_id` (15 above and below), and this result is
  used only when it spans several lines and explains more characters of the value than the
  best single line. If nothing matches and the range was valid, the whole range is covered.
- **Boxes (user choice)**: one rectangle for the part on the first line, and one rectangle for
  all the other lines (to cover only what is needed: the label at the start of the first line
  stays visible). Everything between the first and the last line is covered, so a middle line
  cannot be missed.
- **Setting** `wrappedValues` (INI `detection/wrappedValues`, default on, Detection tab "Detect
  values wrapped over several lines"); `DetectOptions::wrappedValues`; CLI `--no-wrap`. Off =
  Python parity (prompt and schema byte-identical; golden tests and
  `python/compare_detection.py`, which passes `--no-wrap`).

---

## 4. Environment facts (checked 2026-11-10)

- OS: Windows 11 Home 10.0.26200. Shells: PowerShell 5.1 + Git Bash.
- **Not installed**: MSVC / Visual Studio Build Tools, CMake, Ninja, vcpkg, Qt.
- Installed: Git (`C:\Program Files\Git\cmd\git.exe`), Python launcher `py` with Python 3.13,
  Ollama (`C:\Users\LOICS\AppData\Local\Programs\Ollama\ollama.exe`).
- Python packages present: `rapidocr` (v3), `onnxruntime` **1.31.1**.
- RapidOCR models currently used by the Python script, in
  `C:\Users\LOICS\AppData\Local\Programs\Python\Python313\Lib\site-packages\rapidocr\models\`:

  | File | Size |
  |---|---|
  | `PP-OCRv6_det_small.onnx` | 9 929 594 B |
  | `PP-OCRv6_rec_small.onnx` | 21 234 383 B |
  | `ch_ppocr_mobile_v2.0_cls_mobile.onnx` | 585 532 B |

  The rapidocr package also contains its `config.yaml` with the exact det/rec parameters
  (limit side length, `thresh`, `box_thresh`, `unclip_ratio`, rec image shape, etc.) and the
  word-box computation code. Exact parameters, model I/O shapes and the source files to port are
  recorded in `docs/briefs/M3-detect.md` ("Facts already gathered"). The rec character
  dictionary is stored in the rec model metadata (key `character`).
- Ollama models installed: `gemma4:e4b` (default, 6.6 GB), `gemma4:e2b`, `gemma3:4b`, `qwen3:4b`.
- Windows setting "Use the Print screen key to open screen capture"
  (`HKCU\Control Panel\Keyboard\PrintScreenKeyForSnippingEnabled`) is **0 (off)** on this
  machine. To test the hook against the Snipping Tool (§8), turn it on temporarily.
- The repository path contains a space (`Auto anonymizer`). Autotools-based vcpkg ports (e.g.
  ICU) fail to configure under such a path; see §9.

---

## 5. Target stack (details)

| Concern | Choice |
|---|---|
| Language / build | C++20, MSVC 2022 Build Tools, CMake + Ninja, vcpkg manifest mode (`vcpkg.json`), triplet `x64-windows-static` (/MT static CRT) |
| UI | Qt 6 static: Core, Gui, Widgets, Network. `QGraphicsScene`/`QGraphicsView` canvas, `QUndoStack`, `QSystemTrayIcon`, `QSettings` |
| OCR inference | ONNX Runtime **C API** with the C++ header wrapper in `ORT_API_MANUAL_INIT` mode |
| ONNX Runtime packaging | Official `onnxruntime-win-x64` release zip (pin version, verify SHA256, CMake FetchContent). `onnxruntime.dll` embedded as a resource in the exe, extracted once to `%LOCALAPPDATA%\AutoAnonymizer\runtime\<ort-version>\`, loaded with `LoadLibraryW`, then `GetProcAddress("OrtGetApiBase")` → `Ort::InitApi(api)`. Only that one export is needed, so no import library / delay-load. Rationale: a static ONNX Runtime build is very heavy (protobuf, abseil…). |
| OCR models | The three `.onnx` files above, embedded as Qt resources; sessions created from memory (`CreateSessionFromArray`). Licence: PaddleOCR models Apache-2.0 |
| OCR image ops | OpenCV static, **core + imgproc only** (resize, `findContours`, `minAreaRect`, `getPerspectiveTransform`, `warpPerspective`); polygon unclip = port of pyclipper's (Clipper 1) round offset for exact parity (Clipper2 was planned, unused, dropped after M5) |
| Regex | `QRegularExpression` (PCRE2) with `UseUnicodePropertiesOption` so `\w` matches Python's Unicode `\w`; `(?i)` and lookbehinds work in PCRE2 |
| HTTP / JSON | `QNetworkAccessManager` (plain HTTP to localhost, no TLS needed) for Ollama `/api/chat` and `/api/tags`; `QJsonDocument` |
| Win32 | `SetWindowsHookExW(WH_KEYBOARD_LL)`, `BitBlt` of the virtual desktop, `EnumWindows` / child windows + `DwmGetWindowAttribute(DWMWA_EXTENDED_FRAME_BOUNDS / DWMWA_CLOAKED)`, HKCU Run key |
| DPI | Per-Monitor-V2 DPI awareness in the application manifest |
| Settings | `QSettings` INI at `%APPDATA%\AutoAnonymizer\settings.ini` |
| Tests | Qt Test via CTest + Python parity script |

Expected exe ≈ 60–70 MB (Qt ≈ 20, OpenCV ≈ 5, ORT ≈ 12, models ≈ 32). Idle RAM 30–50 MB.
ORT sessions are created lazily / warmed up in a background thread after startup.

Third-party licences to show in the About dialog: Qt (LGPL-3), OpenCV (Apache-2.0),
ONNX Runtime (MIT), PaddleOCR models (Apache-2.0), Clipper 1 / pyclipper offset port (Boost
Software License), libwebp (BSD-3-Clause) and the small Qt dependencies (libpng, libjpeg-turbo,
zlib, PCRE2, double-conversion). Implemented in the tray menu "About AutoAnonymizer...".

---

## 6. Repository layout (target)

```
CMakeLists.txt, CMakePresets.json, vcpkg.json
resources/        app.ico, icons, app.rc (version info + manifest), models/*.onnx
src/app/          main.cpp, TrayApp, SingleInstance (QLocalServer/QLocalSocket), Autostart, AppSettings
src/capture/      KeyboardHook, ScreenGrabber, WindowList, CaptureOverlay, Magnifier
src/editor/       EditorWindow, CanvasView, CanvasScene,
                  items/    FrameItem, RectItem, EllipseItem, LineItem, ArrowItem, PenItem, TextItem, RedactionItem
                  tools/    one tool class per item type + select tool + crop tool
                  commands/ QUndoCommand subclasses (add, remove, move, resize, change property, crop, scale, expand, AI batch)
                  dialogs/  ScaleDialog, ExpandCanvasDialog
                  PropertiesBar
src/detect/       Models (Box, Word, OcrLine), OrtLoader, OcrEngine (det / cls / rec + word boxes),
                  Rules, Detector, OllamaClient, Redact (mergeBoxes, pixelate, solid), AnalysisWorker
src/settings/     SettingsDialog (tabs: General, Hotkeys, Output, Editor, Detection)
src/ui/           Theme (light/dark tokens), AppStyle (Fusion proxy), Icons (vector), ColorButton
tests/            test_rules, test_spans, test_merge, test_redact, test_ocr_smoke
python/           anonymize.py, auto_anonymizer/, make_samples.py, compare_detection.py
samples/          shared test images (stay at repo root)
scripts/          build-release.ps1
docs/             PLAN.md (this file), TOOLCHAIN.md, BUILD.md, USER_GUIDE.md
```

Model files (~32 MB): decide at M0 between committing them with git-lfs or copying them at
configure time from the local `rapidocr` package (simplest for personal use: copy at configure
time from a CMake cache variable pointing to the models folder, default = the path in §4).

---

## 7. Milestones (do them in order)

### M0 — Toolchain + skeleton

1. Tell the user the exact commands, then install (each one logged immediately in
   `docs/TOOLCHAIN.md` with version, path, size, uninstall command):
   - `winget install --id Microsoft.VisualStudio.2022.BuildTools` with override
     `--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --passive --wait`
     (includes MSVC + Windows SDK; UAC prompt).
   - `winget install --id Kitware.CMake`
   - `winget install --id Ninja-build.Ninja`
   - `git clone https://github.com/microsoft/vcpkg %USERPROFILE%\vcpkg` + `bootstrap-vcpkg.bat`;
     set `VCPKG_ROOT` (user env var). Binary cache default `%LOCALAPPDATA%\vcpkg\archives`.
   - Uninstall section must also cover: Windows SDK / VC redist entries that Build Tools may leave
     (check `winget list` before/after and record the diff), removing `%USERPROFILE%\vcpkg`,
     `%LOCALAPPDATA%\vcpkg`, the `VCPKG_ROOT` variable, and any PATH entries added.
2. `vcpkg.json`: `qtbase` (features: gui, widgets, network, png, jpeg; static via triplet),
   `opencv4` (`default-features: false`, core + imgproc), `clipper2`.
   First static Qt build takes ≈ 1–2 h: start it **in the background** right after the
   toolchain is installed, and do steps 4–6 meanwhile. It must finish **before any coding agent
   starts**, so every agent worktree restores it from the vcpkg binary cache
   (`%LOCALAPPDATA%\vcpkg\archives`) instead of rebuilding it.
3. Skeleton app: tray icon + menu (Capture region, Capture full screen, Capture all monitors,
   Open image…, Edit clipboard image, Settings…, Exit), single instance, builds to one
   `AutoAnonymizer.exe`. Verify `dumpbin /dependents AutoAnonymizer.exe` lists only system DLLs.
   Root `CMakeLists.txt` calls `add_subdirectory` for every module (`src/capture`, `src/editor`,
   `src/detect`, `src/settings`), each with a stub `CMakeLists.txt` its owner agent will fill.
4. Move the Python code to `python/` (keep it runnable: `py -3.13 python/anonymize.py samples/...`).
   Update README paths.
5. Shared contracts in `src/common/` (list in `CLAUDE.md` → "File ownership per phase"),
   compiled and frozen.
6. Golden test data: `python/make_golden.py` writes the expected outputs of the Python functions
   into `tests/golden/` (cases listed in `CLAUDE.md` → "Tests first"). Commit the generated
   files. Add a CTest harness in `tests/` that M3 tests will plug into.
7. Write the 5 briefs for the next phases into `docs/briefs/` (M1-capture, M2-editor,
   M3-detect, M4-integration, M5-settings) using the template in `CLAUDE.md`.
8. Check once that `/caveman ultra` works inside a subagent (see `CLAUDE.md`).

### M1 — Capture

- `KeyboardHook`: LL hook installed on the GUI thread (Qt's event loop pumps messages). Callback
  must return in well under 1 s (Windows silently removes slow LL hooks; keep it < 1 ms): match
  configured hotkeys, `return 1` to swallow, post a queued signal. Unhook on exit.
- `ScreenGrabber`: BitBlt the whole virtual desktop in physical pixels **before** showing any
  overlay. `WindowList`: snapshot visible, non-cloaked top-level windows + child controls in
  z-order with DWM extended frame bounds (excludes shadows), taken at hotkey time.
- `CaptureOverlay`: one frameless top-most window **per monitor** (avoids mixed-DPI problems of a
  single spanning window), showing the frozen image dimmed. Drag = region, limited to the monitor
  where the drag started. Hover = highlight snapped window/control; click without drag = capture
  it. Magnifier loupe (8×) near the cursor with crosshair, cursor coordinates and selection size.
  Esc or right-click cancels. Full screen / all monitors modes skip the overlay.
- Result opens a new `EditorWindow`.

### M2 — Editor

- `QGraphicsView` with a base `QGraphicsPixmapItem` + annotation items; zoom (Ctrl+wheel, fit,
  100 %), pan.
- Selection handles (corner/edge resize; endpoint handles for line/arrow), move, delete, z-order,
  copy/paste of items inside the editor.
- Properties bar: stroke color, fill color, line width, arrow heads, font family/size/bold, text
  background, redaction style (pixelate / solid) + pixel size + box color.
- `RedactionItem` renders from the **base image pixels** under it (pixelate) or as a solid fill.
- Crop tool, Scale dialog, Expand canvas dialog: change the base image and transform all items
  (crop → translate; scale → scale geometry; expand → pad + translate). All undoable.
- Export = render the scene without selection handles and editor-only markers.
- Copy: `QMimeData` with the image **and** a `PNG` format entry (some apps prefer it).
- Quick save / Save as (PNG/JPG). Open file / drag & drop / clipboard image open an editor.

### M3 — Detection port (strict parity with Python)

Port 1:1, using the Python files as the spec:

- `models.py` → `Box`, `Word`, `OcrLine`.
- `rules.py` → `Rules` (same patterns and group indices, `_plausible_phone` 9–15 digits) +
  user custom rules from settings.
- `ocr.py` + rapidocr internals → `OcrEngine`: 24 px border with pixel (0,0) color; DBNet det
  (pre-processing + post-processing with params from rapidocr `config.yaml`); cls (angle
  classifier; screenshots are rarely rotated but keep parity); rec (CTC decode, dictionary from
  model metadata); **word boxes from CTC time-step column positions** (port rapidocr's word-box
  calculation); line sort `(round(y0/8), x0)` then re-number ids; `_word_spans`, `span_to_box`.
- `detect.py` → `Detector`: same `_GUIDE` text (filtered by enabled categories), same schema,
  `_parse_json` (strip ``` fences, fallback to first `{…}`), `_norm_category`, `_find_spans`
  (exact, whitespace-insensitive, then a SequenceMatcher-equivalent fuzzy match ≥ 0.7 —
  reimplement matching blocks with `autojunk=False` semantics), repeated-value propagation
  (≥ 4 chars, exact, case-insensitive), AI regions `box_2d` 0–1000 `[y0,x0,y1,x1]`,
  2 attempts on invalid JSON, then continue with rules only.
- `providers/ollama.py` → `OllamaClient`: same payload (`format` = schema, `temperature` 0,
  `num_ctx` 32768, `think`, `keep_alive` "5m"); use streaming so Cancel can abort and progress
  can show "thinking…". Clear error when Ollama is unreachable or the model is missing.
- `redact.py` → `mergeBoxes` / `sameSpot`, pixelate (BOX-filter downscale to
  `max(1, w/pixel_size)` × `max(1, h/pixel_size)`, NEAREST upscale), solid box.
- Hidden CLI for tests: `AutoAnonymizer.exe --detect-json <image> [--no-ai]` prints OCR lines and
  boxes as JSON to stdout and exits (no tray).
- `python/compare_detection.py`: runs the Python pipeline and the C++ CLI on every `samples/*`
  image and reports OCR text match rate and box IoU.
- Acceptance: all golden tests from `tests/golden/` (written in M0) pass. Work test by test:
  rules → spans/JSON helpers → merge/pixelate → OCR.

### M4 — Integration

- Editor "Analyze" button + "auto-analyze after capture" setting.
- `AnalysisWorker` on a worker thread: snapshot base image + generation counter → OCR → rules →
  Ollama (unless OCR+rules mode) → padded + merged boxes, filtered by enabled categories.
  Progress bar with stage text + Cancel (atomic flag checked between stages; aborts HTTP reply).
- On finish: if generation unchanged → add boxes as `RedactionItem`s in one undo macro
  "AI analysis (N regions)" + status message; else discard and offer re-run.
- Ollama unreachable / model missing → message with a "Run OCR + rules only" action.
- ORT sessions warm up in the background at app start.

### M5 — Settings, polish, release

- `SettingsDialog` with all fields of §3.15; hotkey capture widgets; Ollama model list from
  `/api/tags`; custom regex table with live test.
- First-run tray balloon explaining that the app takes over PrtSc.
- About dialog with licences (§5).
- `scripts/build-release.ps1` → `dist/AutoAnonymizer.exe`.
- Docs: `docs/BUILD.md`, `docs/USER_GUIDE.md`, README updated.

---

## 8. Verification

- `ctest`: rules (cases mirroring Python behaviour, including Unicode `\w`), `findSpans`,
  `spanToBox`, `mergeBoxes`, pixelate output, OCR smoke test on `samples/terminal.png`.
- Parity: `py -3.13 python/compare_detection.py` → OCR line text identical on ≥ 95 % of lines and
  AI-off box IoU ≥ 0.9 vs Python on all samples.
- Portability: copy `AutoAnonymizer.exe` alone into an empty folder and run it;
  `dumpbin /dependents` shows only system DLLs.
- Manual end-to-end checklist:
  - PrtSc with the Win11 "Print Screen opens Snipping Tool" setting still ON → our overlay appears.
  - Window snapping, magnifier, multi-monitor; full-screen and all-monitors modes.
  - Every tool; handles; undo/redo; crop/scale/expand then Analyze.
  - Analyze with Ollama stopped → fallback offer. Auto-analyze setting.
  - Copy then paste into Paint; quick save and Save as in PNG and JPG.
  - Two editors open at once.
  - Start-with-Windows toggles the registry value.
  - Tray Exit removes the hook (PrtSc goes back to Windows).

---

## 9. Known pitfalls / notes for the implementer

- LL keyboard hook: Windows drops it if the callback exceeds `LowLevelHooksTimeout`; never do work
  inside it. It needs a message loop on the installing thread (the Qt GUI thread has one).
- Alt+PrtSc is a Windows shortcut too; only swallow combinations that are configured.
- Mixed-DPI multi-monitor: capture with BitBlt in physical pixels under Per-Monitor-V2 awareness;
  map overlay logical coordinates to physical pixels per monitor (`devicePixelRatio`).
- `RedactionItem` must sample the **base image**, never a cached render, so the exported result
  is always really redacted.
- Pixelation with a small pixel size on large text can remain readable — solid box is the safest
  option (same warning as the Python README).
- Static Qt needs its plugins imported (`qwindows` platform, `qjpeg` image format); with Qt's CMake
  `qt_add_executable` / `qt_import_plugins` this is automatic for static builds — verify.
- `QRegularExpression` needs `UseUnicodePropertiesOption` for Python-like `\w` / `\b`.
- Detection logs currently go to stderr in Python; the C++ worker reports progress via signals.
- vcpkg: the host triplet must be the same static triplet (`--host-triplet
  x64-windows-static-release`, `VCPKG_HOST_TRIPLET` in `CMakePresets.json`). With the default
  host triplet (`x64-windows`), vcpkg builds a second, host Qt with all default features (ICU,
  OpenSSL, PostgreSQL...), and ICU's autotools configure fails because of the space in the
  repository path ("C compiler cannot create executables", LNK1104 on `anonymizer\...`).
  Never add a dependency whose port uses autotools/make without checking this.
- vcpkg binary cache and line endings: vcpkg hashes the overlay triplet file
  (`triplets/x64-windows-static-release.cmake`) into every package ABI. With
  `core.autocrlf=true`, a fresh worktree checked the triplet out with CRLF while the cache was
  built from an LF copy: "Restored 0 package(s)" and Qt was about to be rebuilt from source.
  `.gitattributes` now forces `triplets/*.cmake text eol=lf`. If a configure log shows
  "Restored 0 package(s)", compare `sha1sum triplets/*` with a worktree that restored fine.
- Path length: vcpkg's Qt install writes files such as
  `build\vcpkg_installed\x64-windows-static-release\Qt6\plugins\platforms\objects-Release\QWindowsDirect2DIntegrationPlugin_init\QWindowsDirect2DIntegrationPlugin_init.cpp.obj`.
  Under a long worktree name (e.g. `.claude\worktrees\frontend-redesign-professional-54fba6`)
  the full path passes 260 characters and the configure fails with "The system cannot find the
  path specified". Fix used on 2026-11-11: delete `build\`, create a short junction
  (`New-Item -ItemType Junction -Path C:\Users\LOICS\Dev\aa-redesign -Target <worktree>`) and run
  `tools/build.ps1` from the junction path. Remove the junction with
  `cmd /c rmdir C:\Users\LOICS\Dev\aa-redesign` (removes the link only). Never use
  `Remove-Item -Recurse` on it: PowerShell 5.1 would delete the worktree's files through it.
- Modal dialogs (§3.14): never call `QDialog::exec()` without setting a modality first, and never
  use the static `QMessageBox::warning/...`, `QFileDialog::get...`, `QColorDialog::getColor`
  helpers. They are application-modal: Qt then drops all input to every other window, and a
  capture started meanwhile shows a frozen overlay (only Esc works). Use `src/ui/Dialogs.h`
  (window-modal, blocks only the dialog's own window) or a non-modal window. Guard test:
  `test_dialogs` (a click on another window must get through while the dialog is open).

---

## 10. Progress log

Update this section after every merged work package and before starting agents (see
`CLAUDE.md` → "Running out of tokens"). The workflow rules (agents, ownership, caveman, briefs,
resume procedure) are in `CLAUDE.md` → "Agentic workflow".

### Running work packages

One line per package while it runs. A new session uses this table to resume after an interruption.

| Package | Brief | Branch | Worktree path | State |
|---|---|---|---|---|
| M1-capture (agent A) | `docs/briefs/M1-capture.md` | `worktree-agent-a04a72d72d9c6a949` | `.claude/worktrees/agent-a04a72d72d9c6a949` | **merged** (c5bfb9d..5f21e68; test_hotkeys + test_snapping pass) |
| M2-editor (agent B) | `docs/briefs/M2-editor.md` | `worktree-agent-a4282106e6fe5a9b9` | `.claude/worktrees/agent-a4282106e6fe5a9b9` | **merged** (ad74c1c, 8fd1926, review fixes 6caed9a; test_editor 21/21 pass) |
| M3-detect (agent C) | `docs/briefs/M3-detect.md` | `worktree-agent-a7be086ec26cfe8ff` | `.claude/worktrees/agent-a7be086ec26cfe8ff` | **merged** (bdeeafa, 9b5e108, f45b710, 092a4a9, review fixes 6679f56; 8 detect tests pass; PARITY OK) |
| M4-integration (agent D) | `docs/briefs/M4-integration.md` | `worktree-agent-a84c0b3a60ff825f1` | `.claude/worktrees/agent-a84c0b3a60ff825f1` | **merged** (747f359, 739b3e2, 28b84e1, review fixes 3dc4f3c; merge 2085ecd; test_analysis 15 cases pass) |
| M5-settings (agent E) | `docs/briefs/M5-settings.md` | `worktree-agent-ab78471a3d6a411d9` | `.claude/worktrees/agent-ab78471a3d6a411d9` | **merged** (d898715, 0a22377, review fixes 79d901c; merge 550c16f; test_settings 10 cases pass) |
| V1-fixes (verification) | `docs/briefs/V1-fixes.md` | `worktree-agent-a308cedd8136bfe04` | `.claude/worktrees/agent-a308cedd8136bfe04` | **merged** (7a920fa, a3230b1, review fix d800fb3; merge 3a94eee; test_settings new cases pass) |
| P1-capture-arrows | `docs/briefs/P1-capture-arrows.md` | `worktree-agent-a55bae730a454422b` | `.claude/worktrees/agent-a55bae730a454422b` | **merged** (245ddd6, fd0bccf, review fixes 7cd03bd; merge 55d7946; 17/17 pass, 0 warnings) |
| P2-editor-precision | `docs/briefs/P2-editor-precision.md` | `worktree-agent-a6129a3cdc077048b` | `.claude/worktrees/agent-a6129a3cdc077048b` | **merged** (190c88e, 2ba5395, review fixes d880fe3; merge e8580e2; test_editor 31 cases pass) |
| T1-tight-boxes | `docs/briefs/T1-tight-boxes.md` + `docs/briefs/T1-tight-boxes-fixes.md` | `worktree-agent-a03a54f50cf7b5696` | `.claude/worktrees/agent-a03a54f50cf7b5696` | **merged** (rounds: 42342e6, round 2 2d9eeec merged as 9c66b13; 16/16 pass, 0 warnings, PARITY OK; user checked it in the app: "looks good"; merged into `main`) |
| W1-wrapped-values (orchestrator, no agent) | §3.23 (no brief: orchestrator alone) | `claude/beautiful-ride-1xr6f2` | cloud session (Linux container), no local worktree | **merged into `main`** (CI green on the branch, run 43214436386: 0 warnings, 18/18; user check pending, from `main`) |

Feature branch (orchestrator) for M4–M5: `claude/m4-m5-6bad21`, worktree
`.claude/worktrees/m4-m5-6bad21`, cut from `claude/ai-screenshot-app-continue-45269f` (`92b9ad4`)
and pushed with `git push origin HEAD:claude/ai-screenshot-app-0502e3` (the project's feature
branch on GitHub; it is checked out in another local worktree, so never check it out here).
M1–M3 agents started from commit `6390add`, M4–M5 agents from `a96df66`; all five agent
worktrees/branches are merged and can be removed. Check a running agent: `git log --oneline a96df66..<branch>` and
`git -C <worktree path> status --short`; restart with the resume procedure in `CLAUDE.md`.

### History

| Date | Milestone | State | Notes |
|---|---|---|---|
| 2026-11-10 | Planning | Done | Plan approved by the user. Nothing installed, no code written yet. |
| 2026-11-10 | Workflow | Done | Agentic workflow, token rules and resume procedure written in `CLAUDE.md`. |
| 2026-11-10 | M0 | In progress | Toolchain installed and logged (`docs/TOOLCHAIN.md`). Python moved to `python/`. Contracts, stubs, tray app, `tools/build.ps1`, golden data (`tests/golden/`), briefs (`docs/briefs/`) committed (71c52e1). `/caveman ultra` not available to subagents → briefs use `/caveman`. Static Qt vcpkg build started in the background (see "Next steps" step 1 to check or restart it); first app build + `test_common` not done yet. |
| 2026-11-10 | M0 | In progress | First vcpkg run failed on ICU (host Qt build + space in path, §9). Fixed by using the static triplet as host triplet; rebuild restarted (only qtbase left; OpenCV, Clipper2, libpng, libjpeg-turbo, pcre2, zlib already built and cached). ONNX Runtime 1.31.1 pinned and rapidocr facts added to the M3 brief. `.gitattributes` added. |
| 2026-11-10 | M1–M3 | Started | New session. Cache miss found and fixed (triplet CRLF, §9, commit 6390add); `test_common` passes in a fresh worktree with 16 packages restored from the cache. Agents A, B, C launched (table above). Agent worktrees were created from `main` instead of the feature branch: each agent was told to run `git merge --ff-only 6390add` first (see `CLAUDE.md` → "Starting agents"). |
| 2026-11-10 | M3 | Merged | Detection port merged last. Sonnet review: 0 blocking, fixes in 6679f56 (extracted `onnxruntime.dll` verified by SHA-256 against the embedded copy and loaded with `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32`; hash-named fallback when the file is locked; cancel between det/cls/rec; `std::exception` caught; images above 40 MP rejected; Ollama total deadline timer; 404 = model missing). Full `ctest` 13/13 pass, 0 warnings; `py -3.13 python/compare_detection.py` = PARITY OK (100 % text, IoU 1.000 on all samples). Facts from agent C: Clipper2 is NOT used (pyclipper is Clipper 1; its round offset was ported for exact parity) so `clipper2` can be dropped from `vcpkg.json`; Qt here has no WebP decoder (the app cannot open `.webp`; a test PNG copy is in `tests/detect/data/`); when Ollama fails, `detect()` returns the OCR + rules boxes plus `error` (Python aborted) and the M4 brief now uses that; the first build of each worktree downloads the 83 MB ORT zip. Orchestrator: contract `aa::warmUpDetector()` added to `DetectApi.h` (implemented in `src/detect/OcrEngine.cpp`). Exe (RelWithDebInfo, ORT + models embedded) = 105 MB: check the release build size against the 60–70 MB estimate. |
| 2026-11-10 | M4 + M5 | Started | New session (worktree `m4-m5-6bad21`). `tools/build.ps1 -Test .` in a fresh worktree: 16 packages restored from the cache, 0 warnings, 13/13 pass. Orchestrator commit `a96df66`: root `CMakeLists.txt` adds `src/editor/analysis` and `tests/CMakeLists.txt` adds `tests/editor/analysis` when present (agent D owns neither file); M4 brief got build-wiring notes. Agents D (M4) and E (M5) launched from `a96df66`. User chose to do the manual check of M1 + M2 (Next steps 2) in parallel with the agents. |
| 2026-11-10 | M1 + M2 manual check | Done | User ran the capture + editor checklist (Next steps 2) on `build/default/bin/AutoAnonymizer.exe` from `a96df66`: "everything seems to work properly". No bug logged; the user reports issues found later in normal use. |
| 2026-11-10 | M4 + M5 | Review | Agents finished (M4: `747f359`, `739b3e2`, `28b84e1`, `test_analysis` 12 cases pass; M5: `d898715`, `0a22377`, `test_settings` 8 cases pass, release exe 69.7 MB, system DLLs only). Sonnet reviews: M4 0 blocking (exit-time thread join, stack QMessageBox during editor close, "Cancelling..." overwritten, fallback button with 0 boxes); M5 1 bug (release script accepted a dynamic CRT because `vcruntime140.dll` is in System32) + risks (model-list thread not joined at exit, bare-key hotkeys accepted, dumpbin exit code unchecked, hook removal on hide). Fixes sent back to both agents. Open for the orchestrator: `aa_settings` uses the editor-internal `expandFilenamePattern` (`src/editor/EditorOutput.h`); move it to `src/common` later. Not done from §7 M5: About dialog with licences, `docs/BUILD.md`, `docs/USER_GUIDE.md`. |
| 2026-11-10 | M4 + M5 | **Merged** | M4 merged first (2085ecd; review fixes 3dc4f3c: `AnalysisWorker::shutdownAll` cancels and joins detection threads on `aboutToQuit` (3 s total), heap message boxes guarded by `QPointer`, "Cancelling..." kept, error with no boxes shows OK only). Then M5 (550c16f; review fixes 79d901c: release script rejects `vcruntime*`/`msvcp*`/`concrt*`/`vccorlib*`/`msvcr*`/`ucrtbase*` and checks the dumpbin exit code; hotkeys validated with `capture::parseHotkey`, a bare key only for PrintScreen/F1–F24; model-list thread joined at quit, 2 s; HotkeyEdit hook removed on hide/done; `aa_editor`/`aa_capture` linked PRIVATE). Pitfall: my `a96df66` CMake edit raced with the first configure, so `test_analysis` was not registered until `tools/build.ps1 -Reconfigure`; after a CMake change, check the test count. Orchestrator commit 6cdaf56 (`src/app/`): `aa::installAnalysisHandler()` in `main.cpp`, app links `aa_analysis` + `Qt6::Concurrent`, `aa::warmUpDetector()` on a QtConcurrent thread joined on `aboutToQuit`, tray-menu/tray-click captures delayed 200 ms (hotkeys immediate). Full `ctest` 15/15 pass, 0 warnings. App starts; working set 135 MB once the warm-up has loaded ORT + models (plan estimated 30–50 MB idle before models). Release exe by agent E: 69.7 MB, system DLLs only. Not verified: Analyze/auto-analyze/Settings/tray Exit by hand (part of Next steps 6). |
| 2026-11-10 | Cleanups | Done | User chose all cleanups and **WebP support** (§3.13). `vcpkg.json`: `clipper2` removed, `qtimageformats` (webp feature only) added; only libwebp + qtimageformats were built (qtbase restored, not rebuilt); `src/app/CMakeLists.txt` imports `Qt6::QWebpPlugin` (configure fails if missing). Editor *Save as* offers lossless WebP (`writeImage` quality 100); `AutoAnonymizer.exe --detect-json samples/burp-request-pro-1200w-1200w.webp --no-ai` now reads the WebP sample (exit 0). `expandFilenamePattern`/`sanitizeFileName` moved to `src/common/FileNames.{h,cpp}` (editor keeps them via `using`; settings no longer links `aa_editor`). Tray menu *About AutoAnonymizer...* with version, settings path and third-party licences. New `docs/BUILD.md`, `docs/USER_GUIDE.md`; README points to them. Pitfall: a full relink of all test executables hit `LNK1102: out of memory` (free commit 7.3 GB while Ollama held 4.5 GB); `$env:CMAKE_BUILD_PARALLEL_LEVEL='4'` before `tools/build.ps1` fixed it. Full `ctest` 15/15 pass, 0 warnings. Not verified: WebP save and the About dialog by hand (Next steps 6). |
| 2026-11-11 | Verification (§8) | In progress | New session, worktree `verification-aade3e` (from `75debfd`). Automated part **passed**: `tools/build.ps1 -Test .` in a fresh worktree, 0 warnings, 15/15 pass. Parity: first run printed PARITY FAILED on `terminal.png` (C++ 4 boxes vs Python 7) because the `--detect-json` CLI reads the user's `%APPDATA%\AutoAnonymizer\settings.ini` (categories `ip_address`/`hostname` unchecked, `padding=0`); with `APPDATA` set to an empty folder: **PARITY OK** (4 samples, 100 % text, IoU 1.000). Follow-up: `python/compare_detection.py` must run the CLI with an isolated `APPDATA` (agent C file). Release: `scripts/build-release.ps1` → `dist/AutoAnonymizer.exe` **70.2 MB** (73 577 472 B; estimate 60–70 MB; +0.5 MB vs M5 = WebP), system DLLs only. Portable: exe alone in an empty folder starts, extracts `onnxruntime.dll` (17.3 MB) to `%LOCALAPPDATA%\AutoAnonymizer\runtime\`, working set 134 MB / private 65 MB after 10 s (warm-up loads ORT + models; plan estimate 30–50 MB idle was without models: lazy loading is a possible discussion with the user), second launch exits with code 0. Manual checklist: see the next row. |
| 2026-11-11 | Verification manual checklist | **Passed** | User clicked, Claude guided, on the portable release exe (code `75debfd`), with the user's own `settings.ini` (auto-analyze ON, `think=true`, `gemma4:e4b`). Capture + editor items of §8 (snapping, loupe, multi-monitor, full screen/all monitors, every tool, handles, undo/redo, crop/scale/expand, copy to Paint, quick save, Save as PNG/JPG, two editors) were already passed in the M1 + M2 check. Batch 1: PrtSc with the Win11 "Print screen opens screen capture" setting **ON** → our overlay; tray *Capture full screen* (menu not in the grab) + auto-analyze adds boxes; tray *Capture region* (menu not in the overlay); *About AutoAnonymizer...* (version, settings path, licences). Batch 2 (Ollama running, `samples/contact_card.png`): Analyze (progress + stage text, editing still possible, dashed marker, tooltip, one Ctrl+Z removes all / Ctrl+Y restores), Cancel adds nothing, crop during analysis → results discarded + re-run question → re-run works. Batch 3: Ollama quit → Analyze offers the OCR + rules fallback, which adds the rule boxes; model-list Refresh shows an error, then lists the models after Ollama restarts; hotkey field records `Print`; regex tester matches; General/Output/Editor tabs OK; *Start with Windows* writes HKCU `Run` value `AutoAnonymizer` = quoted exe path. Batch 4: unticking removes the `Run` value; `.webp` opens (Open image + drag & drop); *Save as* WebP → lossless file (`RIFF`/`WEBP`/`VP8L`). Batch 5: tray Exit during an analysis quits within ~3 s with no error; PrtSc then opens the Snipping Tool again (hook removed); Windows setting turned OFF again (registry 0 checked). Findings: (1) pressing **Enter** in the regex test field triggers the default OK button and saves the dialog (user wants Enter there not to close it) → package `V1-fixes`; (2) deleting custom rules left stale `customRules\N\...` rows in the INI (harmless, `size` governs) → fixed by the orchestrator in `src/common/AppSettings.cpp` (`save()` removes the group first) + new `test_common` case `settingsSaveDropsRemovedCustomRules`; (3) parity script reads the user's settings → `V1-fixes`. |
| 2026-11-11 | Release to `main` | Done | User asked to merge into `main`. `main` (`d79353f`, the original Python CLI) had no other commits, so it was fast-forwarded to the verified feature branch (this commit) in the root checkout and pushed (`git push origin main`). `claude/ai-screenshot-app-0502e3` points to the same commit. Build of `main` (`e1d21bb`) in the root checkout: `tools/build.ps1 -Test .` 0 warnings, 15/15 pass; `scripts/build-release.ps1` → `dist/AutoAnonymizer.exe` 70.2 MB, system DLLs only. |
| 2026-11-11 | V1-fixes | **Merged** | Agent (Opus, medium, worktree `agent-a308cedd8136bfe04`): Settings dialog event filter eats Return/Enter in the rule test field and the rules table (the table opens the current cell editor, only when the table itself has focus; an open cell editor still commits; other fields keep Enter = OK); `python/compare_detection.py` runs the CLI with `APPDATA` = an empty temporary folder. New `test_settings` cases `enterInRuleTestFieldKeepsDialogOpen`, `enterInRulesTableKeepsDialogOpen`, `enterInRuleSpinBoxOpensNoEditor`, `enterInOtherFieldStillAccepts`. Sonnet review: 0 blocking; 1 risk fixed (d800fb3: Enter ignored by the group spin box bubbled to the table and opened another cell's editor). After merge 3a94eee: `tools/build.ps1 -Test .` 0 warnings, 15/15 pass; `py -3.13 python/compare_detection.py` = PARITY OK **with the user's customised settings file in place**. Not re-checked by hand: Enter in the dialog (covered by the tests). |
| 2026-11-11 | UI redesign | **Merged into `main`** | New session, worktree `.claude/worktrees/frontend-redesign-professional-54fba6`, branch `claude/frontend-redesign-professional-54fba6` (from `main` `498b0f6`). Done by the orchestrator alone (no agent): decisions in §3.18. New module `src/ui/` (`aa_ui`: `Theme`, `AppStyle`, `Icons`, `ColorButton`), editor window rebuilt (tool rail, actions bar, contextual properties bar, Analyze ▾ model menu, zoom drop-down), settings dialog restyled (model drop-down, font previews, color drop-downs, tab icons), tray menu icons, `aa::ui::installTheme` in `main.cpp`. Contract change: `AnalysisChoice` + `IEditorDocument::analysisChoice()` (default implementation, `src/common/EditorApi.h`), used in `AnalysisController::start`. Dev tool `tools/ui_preview` renders both themes to PNG (checked: all 10 tools fit in a 640x460 window, spin arrows visible in dark mode). Build through the junction `C:\Users\LOICS\Dev\aa-redesign` (path length, §9): `tools/build.ps1 -Test .` 0 warnings, 15/15 pass. The user tested the build in the real app and asked to push it to `main`: `main` fast-forwarded to the branch tip and pushed (`git push origin HEAD:main`); root checkout fast-forwarded too. Release from the root checkout: `scripts/build-release.ps1` -> `dist/AutoAnonymizer.exe` **70.3 MB** (73 664 512 B), system DLLs only. |
| 2026-11-11 | Tight boxes | **Merged into `main`** | New session, worktree `agitated-khayyam-5fbd4d`, branch `claude/redaction-box-placement-a04280` from `main` `d97ee80`. User asked for more precise redaction boxes (AI boxes too big on tight text); plan approved (§3.19). Orchestrator contract changes in `src/common/` (`Word::charCenters`, `AppSettings::tightBoxes` + INI key `detection/tightBoxes`, `DetectOptions::tightBoxes`, `finalizeBoxes(boxes, padding, image)` declared). Contract commit `5780807`. First run + review round 1 merged as `42342e6` (16/16 pass, 0 warnings, PARITY OK; mean tight box height 17 px vs 22-24 px; first-run tests had drawn no real glyphs under `QT_QPA_PLATFORM=minimal`, now `minimal:enable_fonts`). Second Sonnet review: trusted inward snapping still unsafe; round 2 sent (brief `docs/briefs/T1-tight-boxes-fixes.md`). Round 2 merged as `9c66b13`: one horizontal rule for every estimate (an edge moves outward over ink within half a character, min 5 px, capped at 2 windows / 1.5 characters; otherwise it trims inward through blank columns only; never crosses ink inward), trust machinery and sliver rule removed, overlapping lines do not steal dots/accents; new tests `narrowEndGlyphs`, `wholeLineCutBox`, font check. Orchestrator read `snapSpan` (`src/detect/Refine.cpp`): rule as specified. Full build 0 warnings, 16/16 pass, PARITY OK. Tight mean box height 17-17.5 px (was 22-24 px), widths about equal. Known: lines whose blank gap is at most a quarter of the line height share their ink band (covers more, never less). The user checked the boxes in the real app ("looks good") and asked to merge: `main` fast-forwarded to this branch and pushed; root checkout fast-forwarded. Coding agent T1 started (Opus, medium, worktree isolation): branch `worktree-agent-a03a54f50cf7b5696`. |
| 2026-11-11 | Precise placement | Started | New session, worktree `screenshot-precision-agents-0f9c7f`. User request + defaults in §3.20. Orchestrator commit `2d1c535` (contract: `AppSettings::arrowKeysMoveCursor`, `AppSettings::editorMagnifier`, `CaptureOptions::arrowKeysMoveCursor`; tray wiring; Settings General checkboxes; `test_settings` case `precisionCheckboxes`). Briefs `docs/briefs/P1-capture-arrows.md`, `docs/briefs/P2-editor-precision.md`; agents P1 + P2 launched. |
| 2026-11-11 | Precise placement | **Merged into `main`** | P1 capture (Sonnet review: 0 blocking, 7 risks; round 1 7cd03bd: press + arrow starts the drag at once, per-monitor clamping with pure `nudgeOnMonitors` (no landing in layout gaps, drag stays on its start monitor), `SetCursorPos` read-back is the truth, only plain/Shift arrows, OS-cursor snap of events only at fractional DPR; new test `test_nudge`). Merged 55d7946. P2 editor (Sonnet review: 0 blocking, 6 risks; round 1 d880fe3: a real move ends the nudge, nudge cleared on tool/image change, loupe text/rect cached and repaint limited, loupe rendered with `EditorScene::renderClean` (no handles, crop shade skipped while exporting), synthetic move ignored, only plain/Shift arrows, view takes focus on enter with a drawing tool). Merged e8580e2. Full build 0 warnings, 17/17 pass (test_editor 31 cases). Known: both settings apply to editors opened after the change (snapshot, like the other editor defaults). User checked it in the app ("That's good") and asked to merge: `main` fast-forwarded and pushed. |
| 2026-11-11 | Resize cursors | **Merged into `main`** | New session, worktree `.claude/worktrees/resize-cursor-adaptation-4c438d`, branch `claude/resize-cursor-adaptation-4c438d` (from `main` `735152f`). Done by the orchestrator alone (small change, no agent): §3.21. Build through the junction `C:\Users\LOICS\Dev\aa-cursor` (path length, §9; remove with `cmd /c rmdir C:\Users\LOICS\Dev\aa-cursor`). Commit `a34f1b7`, pushed. `tools/build.ps1 -Test .` 0 warnings, 17/17 pass; new `test_editor` case `resizeHandleCursors` passes. The user asked to merge: `main` fast-forwarded to this branch and pushed; root checkout fast-forwarded; junction removed. |
| 2026-11-11 | GitHub CI/CD | **Merged into `main`** | New session, worktree `.claude/worktrees/github-ci-cd-workflows-d7c5b9`, branch `claude/github-ci-cd-workflows-d7c5b9` (from `main` `735152f`). User asked for: a build workflow that uploads the exe as an artifact, a test workflow, a CI workflow calling both on every push, a release workflow on tags `v*.*.*`. Added `.github/workflows/{ci,build,test,release}.yml` and composite actions `.github/actions/{setup-build,save-vcpkg-cache}` (described in `docs/BUILD.md` §6). Choices: CI runs on every branch push (tests `needs: build` so they reuse the vcpkg cache the build saved); vcpkg binary cache = `C:cpkg-archives` in the Actions cache, keys end with the run id, saved only when vcpkg added packages, also on failure; build from a junction `C:a` (path length, §9); RapidOCR 3.10.0 models downloaded from ModelScope and checked by SHA-256 (no Python on the runner), so `src/detect/CMakeLists.txt` now takes the default of `AA_RAPIDOCR_MODELS_DIR` from the environment variable of the same name when set; release requires the tagged commit to be on `main`, warns when the tag differs from the CMake project version (0.1.0), runs build + tests, then `gh release create` with `AutoAnonymizer.exe` + `.sha256`. Validated only as YAML locally (no `gh`/actionlint here). The user checked the pipeline on GitHub ("ça fonctionne") and asked to merge: `origin/main` (resize cursors, `79539f6`) merged into the branch, then `main` fast-forwarded and pushed. |
| 2026-11-12 | Settings non-modal | **Merged into `main`** (CI green; user check pending, from `main`) | Cloud session (Linux, no local build), branch `claude/youthful-wozniak-5f0wb8` from `main` `63c1b94`. Bug from the user: a capture taken while Settings was open froze the overlay (only Esc worked), because `openSettingsDialog` used `QDialog::exec()` (application-modal: Qt blocks input to every other window). Done by the orchestrator alone (§3.14): contract `SettingsApi.h` now `showSettingsDialog(settings, onAccepted)` (non-modal, single instance, `WA_DeleteOnClose`, closes on `aboutToQuit`); `TrayApp::showSettings` applies hotkeys / autostart in the callback; About box also non-modal (`TrayApp::about_`). New test case `test_settings` `settingsWindowIsNonModalAndSingle`. Verified only by GitHub CI: run 43181075834 on `d02bb55`, build job green (exe artifact `AutoAnonymizer`), test job 17/17 pass (`test_settings` included). |
| 2026-11-12 | CI log upload fix | **Merged into `main`** (CI green) | The user found why CI run 5 on `main` failed: `actions/upload-artifact` refuses files under different roots (`build/*.log` on `D:` in the checkout, `%VCPKG_ROOT%/buildtrees/**/*.log` on `C:`): "The rootDirectory ... is not a parent directory of the file". `build.yml` and `test.yml` now copy the vcpkg logs into `build/vcpkg-logs/` (step "Collect the vcpkg logs", `continue-on-error`) and upload `build/*.log` + `build/vcpkg-logs/`. Same branch as the Settings fix; the push cancelled CI run 43177581172 (Settings fix only) and started a new one covering both (run 43181075834: "Collect the vcpkg logs" and "Upload the build and test logs" succeed, artifact `test-logs-1`). |
| 2026-11-12 | All dialogs window-modal | **Merged into `main`** (CI green on the branch; user check pending, from `main`) | User: "fix this before merging to main" (the other dialogs that froze a capture the same way). New `src/ui/Dialogs.{h,cpp}` (window-modal helpers) used by the editor (Scale, Expand + margin color, Save as, save errors), `AnalysisController` boxes (`setWindowModality(Qt::WindowModal)`), `ColorButton` ("Custom color..."), the Settings folder picker and the tray *Open image...* (owned by an invisible `TrayApp::dialogOwner()`, re-entry guard; its read error box is non-modal). New test `test_dialogs` (`tests/ui/`, registered in `tests/CMakeLists.txt`): a click on another window gets through while a helper dialog is open, and a plain `exec()` dialog blocks it (control). Same branch `claude/youthful-wozniak-5f0wb8`; no local build (Linux cloud session). CI run 43200809363 (`872d03b`): build job green (app compiles), test job failed to compile `test_dialogs.cpp(142)`: C2248 `QFileDialog::accept` is protected; fixed by calling it through `QDialog*` (`dc861b5`). CI run 43211282466 (`dc861b5`): build job green (exe artifact `AutoAnonymizer`), test job 18/18 pass incl. `test_dialogs`, 0 compiler warnings. |
| 2026-11-12 | Early OCR + rules results | **Merged into `main`** (CI green; user check pending, from `main`) | New cloud session (Linux container, no Windows toolchain), branch `claude/blissful-brahmagupta-hmamac` from `main` `63c1b94`. User request + defaults in §3.22. Done by the orchestrator alone (small change, no agent). Compile check in the container: Qt 6.4.2 from apt (`qt6-base-dev`, container only, nothing installed on the user's machine), scratch CMake project building `src/common/*.cpp`, `Redact.cpp`, `Refine.cpp`, `TextHelpers.cpp`, `AnalysisWorker.cpp`, `AnalysisController.cpp` + `test_analysis.cpp` with stubs for `aa::detect` / `setAnalysisHandler`: 0 warnings (`-Wall -Wextra`), `test_analysis` 24/24 pass (6 new cases), 5 runs stable. `src/detect/Detect.cpp` (needs `windows.h`) is compiled only by the Windows CI. CI run 43200841153 on `4e0a3b2`: build 0 warnings, **17/17 tests pass** (`test_analysis` 4.07 s); the run is still marked failed only because the step "Upload the build and test logs" hit the known `rootDirectory ... is not a parent directory` error (logs on drives C: and D:), fixed by commit `d02bb55` on `claude/youthful-wozniak-5f0wb8` (another session), not yet on `main`. Overlap: that branch (commit `872d03b`, "Make every dialog window-modal") also edits `src/editor/analysis/AnalysisController.cpp` (analysis message boxes set to `Qt::WindowModal`): expect a small conflict when the second of the two branches is merged into `main`. Its CI failed on `tests/ui/test_dialogs.cpp(142)`: `QFileDialog::accept` is protected (fix: `static_cast<QDialog*>(dialog)->accept()`); the user was told, not fixed from this session. |
| 2026-11-12 | Merge dialogs branch into `main` | **Done**, CI green | User: "Merge to main, I'll test from there, and resolve conflicts if any". `main` had moved (`da36266`, early OCR + rules results, §3.22). `origin/main` merged into `claude/youthful-wozniak-5f0wb8`: `src/editor/analysis/AnalysisController.cpp` merged automatically and keeps both sides (the `Qt::WindowModal` boxes in `messageBoxAsk` / `messageBoxInform` and the early-results code); only `docs/PLAN.md` conflicted (History + Next steps of both branches kept). Then `main` fast-forwarded to the merge commit and pushed: tests now 18 (`test_dialogs` added); the `main` CI run is the first build of the combined code. CI runs on `main` for `4504849` and `5acd563` were cancelled (pushes from two sessions two minutes apart); run 43236289890 on `5acd563` (the same commit, branch `claude/beautiful-ride-1xr6f2`, which adds the wrapped-values merge on top) is green: build 0 warnings, 19/19 tests pass (`test_dialogs`, `test_settings`, `test_analysis`, `test_wrapped` included), log upload green. `main` after it (`9c152f7`) is docs only. |
| 2026-11-12 | Wrapped values | **Merged into `main`** (user check pending, from `main`) | New cloud session (Linux container, branch `claude/beautiful-ride-1xr6f2` from `main` `63c1b94`). User reported: a Bearer token whose keyword is on the line before is not detected, and long secrets wrapped over several lines get one box per line (the AI sometimes misses a line). Decisions in §3.23 (user: the ids give the range, idea of `end_line_id`; one rectangle for the first line + one for the rest). Orchestrator alone (no agent). New `src/detect/Wrap.cpp` (`WrapLayout`, `extendWrapped`, `findText`, `findAcrossLines`, `wrappedParts`), wrapped paths in `runRules` / `mapModelAnswer`, prompt sentence + optional `end_line_id` in the schema, setting `wrappedValues` (contract `AppSettings`, `DetectOptions`), Settings checkbox, CLI `--no-wrap` (passed by `python/compare_detection.py`), new test `test_wrapped` (20 cases), `test_settings` case `wrappedValuesCheckbox`. Checked in the container with apt Qt 6.4 + GCC (ephemeral, not on the user's machine, so not in `docs/TOOLCHAIN.md`): the portable detect sources + `test_rules`, `test_spans`, `test_prompt`, `test_merge`, `test_detect_mapping`, `test_span_to_box`, `test_wrapped` = 7/7 pass, 0 warnings (`-Wall -Wextra`). Probe on the golden OCR lines of the 4 samples: first version continued the contact card e-mail into the birth date and the terminal token into `jdoe@`; continuation tightened (token-like categories, >= 8 characters, delimiter after the run); now option on = option off on all 4 samples. Not checked here: MSVC build, `test_settings`, `test_tight_boxes`, `test_ocr`, the app (Windows only) -> CI and the user. Pushed as `9d1d528` (CI run 43214436386). Then found that two other sessions work in parallel, not merged into `main` either: `claude/blissful-brahmagupta-hmamac` (OCR + rules results shown before the AI answers; it already uses **§3.22**) and `claude/youthful-wozniak-5f0wb8` (non-modal dialogs). This decision was therefore renumbered **§3.23** (docs + code comments only, commit with `[skip ci]` so the running CI run is not cancelled). A trial merge of this branch with each of them: the code merges cleanly, only `docs/PLAN.md` conflicts (§3 numbering, §10 rows). CI run 43214436386 on `9d1d528` (61 min: the build step rebuilt the vcpkg dependencies): build OK with **0 compiler warnings (MSVC /W4)**, **18/18 tests pass** (incl. `test_wrapped`, `test_settings`, `test_tight_boxes`, `test_ocr`); artifact `AutoAnonymizer` uploaded. The run is marked failed only by the step "Upload the build and test logs" (vcpkg log path outside the checkout), a `main` CI bug already fixed by `d02bb55` on `claude/youthful-wozniak-5f0wb8`: not fixed here to avoid a conflict. | User: "Merge to main, I'll test from there". `main` had moved (both branches above merged, `4504849`): `origin/main` merged into `claude/beautiful-ride-1xr6f2`; only `docs/PLAN.md` conflicted (kept §3.22 early results + §3.23 wrapped values, every §10 row, both Next steps blocks); `Detect.cpp` auto-merged (partial-result callback + wrapped options). Re-checked in the container (detect sources + 7 detect tests incl. `test_wrapped`, GCC, 0 warnings), then `main` fast-forwarded to the merge and pushed (CI on `main`: 19 tests expected). CI run 43236284588 on `main` (`5acd563`) was **cancelled** after 2 minutes in the build step, like the two runs before it on `main` (`da36266`, `4504849`): no newer push and `ci.yml` never cancels running jobs on `main`, so most likely cancelled by hand; not restarted without the user. The merged code has therefore no Windows CI run yet; the user builds it locally. |
| 2026-11-10 | M2 + M1 | Merged | Editor then capture merged into the feature branch before detect (M3 still running; contracts are frozen, so the order does not matter). Sonnet reviews done; fixes applied by the agents (capture 5f21e68: hotkey callback after uninstall, GDI null checks, child-window cap/clipping; editor 6caed9a: base image DPR forced to 1, opaque solid boxes, redaction rect snapped outward without antialiasing, fail-closed pixelate, text committed before image ops, filename sanitizing). Orchestrator fix: `src/app/Autostart.cpp` Run-key path used invalid escapes (now a raw string). Full `ctest`: 5/5 pass, 0 warnings. Not tested yet: UI driven by hand (overlay, drawing, handles, crop Enter/Esc, drop). Review notes left for the manual check: Win/Alt hotkey release side effects, injected PrtSc events are swallowed, overlay Esc focus if SetForegroundWindow fails, mixed-DPI loupe offsets, own windows visible in the frozen grab. |
| 2026-11-10 | Test harness | Done | vcpkg static qtbase has no `offscreen` platform plugin: QTEST_MAIN tests hung. `aa_add_test` now imports `Qt6::QMinimalIntegrationPlugin` and sets `QT_QPA_PLATFORM=minimal`; guard test `test_gui_platform`. Agent A open points for the manual check: Esc focus on the overlay, mixed-DPI mapping, loupe at monitor edges; TrayApp should delay the grab after a tray-menu click (menu fade may be captured). |
| 2026-11-10 | M0 | **Done** | Dependencies built (static Qt 6.11.3, OpenCV 4.14.0, Clipper2 2.0.1). App builds; `test_common` passes (7 tests). `AutoAnonymizer.exe` (RelWithDebInfo, no OCR models yet) = 31.7 MB, depends on system DLLs only (`icuuc.dll` is the Windows ICU forwarder in System32), idle RAM 23 MB, runs from an empty folder, single instance works (second launch exits with code 0). Fixes during M0: `tools/build.ps1` (VS dev shell overrides `VCPKG_ROOT`; PS 5.1 native stderr), tests use `QT_QPA_PLATFORM=offscreen` (QTEST_GUILESS_MAIN rejects `-platform`), settings file moved to `%APPDATA%` with INI section `[app]` instead of `general`. Not verified by Claude: clicking the tray menu entries (stub capture/editor). |
| 2026-12-14 | Release v0.2.0 | **Tag NOT pushed** (proxy refuses tag pushes) | User: check that every branch is merged, then release (no `dev` branch exists; user chose `main`). All 9 remote branches have 0 commits ahead of `main`. Version bumped to 0.2.0 in `CMakeLists.txt`, `vcpkg.json`, `resources/app.rc`, `python/auto_anonymizer/__init__.py`; `release.yml` now has `workflow_dispatch` (input `tag`) that creates the tag itself, modelled on `chinese_study_app`. |

### Next steps

**Release v0.2.0 not yet started**: Actions tab > Release > Run workflow (branch `main`, tag `v0.2.0`); then check workflow "Release" in the Actions tab; when green the release page holds `AutoAnonymizer.exe` + `.sha256`. If it fails, fix on `main`, then `git push origin :refs/tags/v0.2.0`, `git tag -d v0.2.0`, retag (or use v0.2.1).

**Wrapped values (§3.23): merged into `main` on 2026-11-12** (user asked to merge and will test
from `main`). `origin/main` (early OCR + rules results, window-modal dialogs) was merged into
`claude/beautiful-ride-1xr6f2` first, then `main` was fast-forwarded to that merge and pushed.
Nothing running locally. Left:
1. CI on `main` for `5acd563` (run 43236284588) was cancelled after 2 minutes (see History), so
   the merged code has no Windows CI result yet. Either re-run it (Actions tab > run > "Re-run
   all jobs") or rely on the user's local `tools/build.ps1 -Test .`: build with 0 warnings,
   19/19 tests (`test_wrapped`, `test_settings`, `test_analysis`, `test_dialogs` included). The
   branch alone was green in run 43214436386 (18/18, only the then-unfixed log upload step red).
   If red: fix on a new branch from `main`.
2. User check on Windows, from `main` (`git pull`, `powershell -ExecutionPolicy Bypass -File
   tools/build.ps1 -Test .`, run `build/default/bin/AutoAnonymizer.exe`, or the CI artifact):
   a screenshot with `Authorization: Bearer` at the end of a line and the token on the next one
   (OCR + rules only, then with Ollama), and a long token wrapped over 3+ lines: one box on the
   first line + one box over the other lines; Settings > Detection > "Detect values wrapped over
   several lines" off = old behaviour. Also `py -3.13 python/compare_detection.py` = PARITY OK
   (it now passes `--no-wrap`). Bugs found: fix on a new branch from `main`.

**Settings window non-modal + all dialogs window-modal (§3.14) + CI log upload fix: merged
into `main` on 2026-11-12** (user asked to merge and will test from `main`). `origin/main`
(early OCR + rules results) was merged into `claude/youthful-wozniak-5f0wb8` first, then `main`
was fast-forwarded to that merge commit and pushed. Written in Linux cloud sessions: nothing was
built locally; GitHub CI is the only build. Left:
1. Done: CI run 43236289890 on `5acd563` (the `main` code, also containing the wrapped-values
   merge) is green: build 0 warnings, 19/19 tests pass incl. `test_dialogs`, `test_settings`,
   `test_analysis`, log upload green. The runs on `main` itself were cancelled by the
   back-to-back pushes; later commits on `main` up to `9c152f7` are docs only.
2. User check on Windows, from `main` (`git pull` in the root checkout, then
   `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .`, run
   `build/default/bin/AutoAnonymizer.exe`, or the CI artifact `AutoAnonymizer`). For each of:
   Settings, About, editor Scale image..., Expand canvas... (and its margin color), Save as...,
   a color button's "Custom color...", Settings > Output > Browse..., tray Open image...: leave it
   open, press PrintScreen, select a region: the overlay works and a new editor opens. The editor
   that owns the dialog stays blocked until the dialog closes; tray Open image... opens on the
   screen under the cursor. Bugs found: fix on a new branch from `main`.

**Early OCR + rules results (§3.22): merged into `main` on 2026-11-12** (user asked to merge and
will test from `main`; `main` fast-forwarded to `claude/blissful-brahmagupta-hmamac` and pushed,
which starts workflow "CI" on `main`). Nothing running locally. Left:
1. Done: CI build + 17/17 tests green (only the log upload step failed, see History).
2. User check on Windows, from `main`: `git pull` in the root checkout, then
   `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .` (0 warnings, 18/18 pass since the dialog merge),
   run `build/default/bin/AutoAnonymizer.exe`, capture `samples/contact_card.png` with
   auto-analyze on (Ollama mode): the rule boxes must appear while the progress bar still says
   "Asking ... / Thinking...", then the AI boxes; Ctrl+Z twice removes AI then rules boxes;
   Cancel during the AI keeps the rule boxes; with Ollama stopped an error message appears and the
   rule boxes stay.
   Bugs found: fix on a new branch from `main`.
3. Done: the dialog branch `claude/youthful-wozniak-5f0wb8` was merged with `main` on
   2026-11-12 (`AnalysisController.cpp` kept both sides, see History); its CI covers
   `test_analysis`.

**GitHub CI/CD (`docs/BUILD.md` §6): merged into `main` on 2026-11-11.** The user checked the CI run on GitHub
(green). Every push now runs workflow "CI" (build + tests; artifact `AutoAnonymizer`). Nothing running locally. Left:
1. **Release v0.1.0 started 2026-11-11** (user request): annotated tag `v0.1.0` pushed on the `main`
   commit that holds this line; it matches the CMake project version 0.1.0. Check the workflow
   "Release" in the Actions tab; when green, the release page holds `AutoAnonymizer.exe` +
   `AutoAnonymizer.exe.sha256`. If it fails, fix on `main`, then delete and re-push the tag
   (`git push origin :refs/tags/v0.1.0`, `git tag -d v0.1.0`, retag) or use `v0.1.1`.
   Next releases: bump `project(AutoAnonymizer VERSION ...)` in `CMakeLists.txt` and `resources/app.rc`,
   then `git tag -a vX.Y.Z` on a `main` commit and `git push origin vX.Y.Z`.
2. The worktree `.claude/worktrees/github-ci-cd-workflows-d7c5b9` can be removed.

**Resize cursors (§3.21): done, merged into `main` on 2026-11-11** (commit `a34f1b7`; 0
warnings, 17/17 pass). Nothing running. Left: release build from the root checkout
(`powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1`, quit the tray app first);
the worktree `.claude/worktrees/resize-cursor-adaptation-4c438d` can be removed.

**Precise placement (§3.20): both packages merged on 2026-11-11 (P1 `55d7946`, P2 `e8580e2`),
full build 0 warnings, 17/17 tests pass. The user checked both features in the app ("That's good") and asked to merge: `main`
fast-forwarded to this branch and pushed; root checkout fast-forwarded. Nothing running. Left:
release build from the root checkout (`powershell -ExecutionPolicy Bypass -File
scripts/build-release.ps1`, quit the tray app first); agent worktrees `agent-a55bae730a454422b`
and `agent-a6129a3cdc077048b` and the junction `C:\Users\LOICS\Dev\aa-precision` can be
removed.** Started 2026-11-11. Orchestrator worktree
`.claude/worktrees/screenshot-precision-agents-0f9c7f`, branch
`claude/screenshot-precision-agents-0f9c7f` (from `main` `8d5376d`). Build it through the
junction `C:\Users\LOICS\Dev\aa-precision` (path length, §9; remove with
`cmd /c rmdir C:\Users\LOICS\Dev\aa-precision`). Contract + settings commit `2d1c535`
(settings keys, `CaptureOptions::arrowKeysMoveCursor`, tray wiring, two checkboxes, test
`precisionCheckboxes`). Two coding agents (Opus, medium, worktree): P1 capture, P2 editor (table
"Running work packages"). Steps:

1. When both report: `git log --oneline 2d1c535..<branch>`; Sonnet review
   (`caveman:cavecrew-reviewer`) of each branch; send fixes back if needed.
2. Merge P2 (editor) then P1 (capture) into this branch; after each,
   `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .` from the junction
   (0 warnings, 17 tests = 16 + `test_nudge`).
3. User checks by hand in `build/default/bin/AutoAnonymizer.exe` (arrows + loupe in capture and
   editor, both settings off). Then update §10, commit, push, offer to fast-forward `main`.
4. If interrupted: resume procedure in `CLAUDE.md` with the branches in the table.

**T1-tight-boxes (§3.19): done, merged into `main` on 2026-11-11** (user checked it in the app). Nothing running. Left: release build from the root checkout (`powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1`, quit the tray app first); the agent worktree `.claude/worktrees/agent-a03a54f50cf7b5696` can be removed. History of the package: Orchestrator worktree
`.claude/worktrees/agitated-khayyam-5fbd4d`, branch `claude/redaction-box-placement-a04280` (from
`main` `d97ee80`). Contract changes committed there (`Word::charCenters`, `tightBoxes` setting and
`DetectOptions` field, `finalizeBoxes(boxes, padding, image)` declared). One coding agent runs the
brief `docs/briefs/T1-tight-boxes.md`. Steps left for the orchestrator:

1. Done (review rounds 1 and 2). When the agent reports: `git log --oneline <contract commit>..<agent branch>`; Sonnet review
   (`caveman:cavecrew-reviewer`) of that range; send fixes back to the agent if needed.
2. Done (9c66b13, 16/16, PARITY OK). Merge the agent branch into `claude/redaction-box-placement-a04280`;
   `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .` (0 warnings, all pass, test
   count = 15 + the new ones); `py -3.13 python/compare_detection.py` = PARITY OK.
3. Done. Ask the user to check the boxes in the real app (`build/default/bin/AutoAnonymizer.exe`,
   Analyze on `samples/http_request.png` and a tight real screenshot); then update §10, commit,
   push, and offer to fast-forward `main`.
4. If interrupted: resume procedure in `CLAUDE.md` with the agent branch from the History row
   "Tight boxes" (`git branch --list "worktree-agent-*"` lists the candidates).

Older steps (all done except 8):

Always kept current (rule in `CLAUDE.md` → "Documentation duty"). Do them in this order.
Last updated: 2026-11-11, steps 1–7 done (verification passed, V1-fixes merged as 3a94eee,
15/15 tests, PARITY OK) and `main` fast-forwarded to it and pushed. Step 9 (UI redesign) is
merged into `main`, pushed, and released to `dist/` (70.3 MB). Step 8 (a question for the user)
is open. Nothing running.
Orchestrator worktree of this phase: `.claude/worktrees/verification-aade3e` (branch
`claude/verification-aade3e`); every agent worktree is merged and can be removed.

1. **Orient (new session) — done for M4–M5.** Read `CLAUDE.md` and this whole file. Work on the feature branch
   (`git log --oneline -3`: latest commit is the "M1-M3 merged" progress-log commit).
   In a fresh worktree run once: `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .`
   (dependencies restored from the vcpkg cache; ORT zip downloaded; 13 tests must pass).
   If the configure log says "Restored 0 package(s)", see §9 (triplet line endings).
2. **Manual check of M1 + M2 (user, with Claude guiding) — done, passed.** run
   `build/default/bin/AutoAnonymizer.exe`. PrtSc → overlay on every monitor (snapping, loupe,
   drag, Esc, right-click cancel), Ctrl+PrtSc / Shift+PrtSc; editor: every tool, handles,
   undo/redo, crop (Enter/Esc), scale, expand, copy then paste into Paint, Ctrl+S and Save as,
   drop a file, two editors at once. Also the review notes in History (M2 + M1 line). Log
   results and bugs here; fix bugs in the module (a small agent package) before M4 if blocking.
3. **Start M4 and M5 in parallel — done (agents D and E running from `a96df66`).** 2 coding agents in ONE message (`model: "opus"`,
   `effort: "medium"`, `isolation: "worktree"`, never `fork`). Prompt = `/caveman`, then the
   line "First, in your worktree, run `git merge --ff-only <feature branch tip commit>`." (agent
   worktrees start from `main`, see `CLAUDE.md`), then the brief
   (`docs/briefs/M4-integration.md`, `docs/briefs/M5-settings.md`) + `docs/briefs/_common.md`.
   Fill the "Running work packages" table right after launching; commit + push.
4. **Merge M4 and M5 — done (2085ecd, 550c16f, app wiring 6cdaf56).** (Sonnet review first, `tools/build.ps1 -Test .` after each merge), then
   in `src/app/`: call `installAnalysisHandler()` (name reported by agent D) in `main.cpp`,
   link `aa_analysis` in `src/app/CMakeLists.txt`, start `aa::warmUpDetector()` on a
   background thread after startup, and add a short delay (≈ 200 ms) before a capture started
   from the tray menu (menu fade-out would be captured; reported by agent A).
5. **Optional cleanups and M5 leftovers — done** (see History "Cleanups"): clipper2 dropped,
   WebP added, `FileNames.{h,cpp}` in `src/common`, About dialog, `docs/BUILD.md`,
   `docs/USER_GUIDE.md`, README.
6. **Verification** (§8): full `ctest` (15 tests), `py -3.13 python/compare_detection.py`,
   release build with `powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1`
   (writes `dist/AutoAnonymizer.exe`, prints size and `dumpbin /dependents`; agent E measured
   69.7 MB), portable-exe check, manual end-to-end checklist (§8), including for M4/M5: Analyze
   button with Ollama running and stopped (fallback "Use OCR + rules results"), Cancel, crop
   during an analysis (re-run question), auto-analyze setting, every Settings tab (hotkey field
   records PrtSc, model list Refresh, regex tester), tray-menu capture does not show the menu,
   tray Exit returns quickly while an analysis runs; open a `.webp` file and *Save as* WebP; tray
   *About AutoAnonymizer...*. If linking runs out of memory, set `$env:CMAKE_BUILD_PARALLEL_LEVEL='4'`
   before the build script. **Done, all passed** (History "Verification" rows).
7. **V1-fixes — done, merged (3a94eee).** Brief `docs/briefs/V1-fixes.md`: Enter in the Settings regex test
   field / rule table must not close the dialog; `python/compare_detection.py` runs the CLI with
   an empty temporary `APPDATA`. When the agent reports: Sonnet review of its branch, merge into
   `claude/verification-aade3e`, `tools/build.ps1 -Test .` (15 pass), `py -3.13
   python/compare_detection.py` (PARITY OK with the user's own settings file), update §10,
   commit, `git push origin HEAD:claude/ai-screenshot-app-0502e3`. If interrupted: resume
   procedure in `CLAUDE.md` with the branch from "Running work packages".
8. **Open for the user (not started):** idle working set is 134 MB after the model warm-up
   (private 65 MB; plan estimate 30–50 MB idle was without models). Possible option: lazy
   loading of ORT + models on the first analysis (first analysis then slower). Ask the user.
9. **UI redesign (§3.18) — merged into `main` and pushed** (user tested the build). Left:
   - Release build: done (70.3 MB, system DLLs only). To redo it, from the root checkout:
     `powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1` (quit a tray app started
     from `dist/` first, it locks the file).
   - Remove the build junction once the redesign worktree is no longer needed:
     `cmd /c rmdir C:\Users\LOICS\Dev\aa-redesign` (removes the link only; never
     `Remove-Item -Recurse`, see §9).
   - Previews without the tray: `build\default\bin\ui_preview.exe samples\contact_card.png build\ui-preview`.
