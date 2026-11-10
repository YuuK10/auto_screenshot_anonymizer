/caveman

# M5 — Settings dialog and release script (agent E). Runs in parallel with M4.

Goal: the settings dialog implementing `src/common/SettingsApi.h`, and the release build
script. Read `docs/PLAN.md` §3.13 to §3.15, §7 M5.

Owned: `src/settings/**`, `tests/settings/**`, `scripts/**`. Replace
`src/settings/SettingsStub.cpp`.
Contracts: `SettingsApi.h`, `AppSettings.h` (every field), `DetectApi.h` (`ollamaModels`).

Steps (commit after each):
1. Dialog with tabs, editing a copy of the settings; OK validates, writes back, calls `save()`:
   - General: start with Windows, close editor after copy/save, auto-analyze after capture.
   - Hotkeys: region / full screen / all monitors with a key-capture widget that accepts
     PrintScreen (QKeySequenceEdit does not capture Print on Windows: handle it), a Clear
     button, and a duplicate check.
   - Output: save folder (browse), filename pattern with live preview, default format
     (PNG/JPG), JPG quality.
   - Editor: stroke color, fill color, line width, font family/size, default redaction style.
   - Detection: mode (Ollama / OCR + rules only), host, model combo filled by `ollamaModels()`
     in the background with a Refresh button and free text allowed, thinking, timeout, max
     side, categories checklist (all/none buttons), padding, pixel size, box color, custom
     regex rules table (pattern, category, group; add/remove) with a live test field that
     highlights matches and flags invalid patterns.
2. `scripts/build-release.ps1`: loads MSVC like `tools/build.ps1`, builds preset `release`,
   copies the exe to `dist/AutoAnonymizer.exe`, prints its size and the output of
   `dumpbin /dependents` (must list system DLLs only).

Tests (`test_settings`, offscreen): dialog round-trip keeps every field; invalid regex is
rejected on OK; filename preview expands tokens.

Acceptance: `tools/build.ps1 -Test "test_settings"` passes and the app builds.
