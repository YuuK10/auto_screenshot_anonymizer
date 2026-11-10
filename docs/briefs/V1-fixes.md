/caveman

# V1-fixes — two small fixes found during the verification (§8)

## Goal

1. In the Settings dialog, pressing Enter in the custom-rule test field (and in the custom-rules
   table when no cell editor is open) must not close the dialog. Today it triggers the default
   OK button and saves the settings (the user lost a Cancel this way during the manual check).
2. `python/compare_detection.py` must compare against the C++ CLI running with **default**
   settings. Today `AutoAnonymizer.exe --detect-json` reads the user's
   `%APPDATA%\AutoAnonymizer\settings.ini` (unchecked categories, `padding=0`), so the script
   prints `PARITY FAILED` on `terminal.png` on a machine with customised settings.

Read only `docs/PLAN.md` §3.15 (settings dialog) and §8 (verification). Nothing else.

## Branch

Start from the feature branch tip given in the first line of your prompt (`git merge --ff-only`).

## Owned files

- `src/settings/**`, `tests/settings/**`, `python/compare_detection.py`.
- Do not touch anything else (contracts in `src/common/` are frozen; `tests/CMakeLists.txt` is
  the orchestrator's). Report any change needed elsewhere.

## Facts already gathered

- `src/settings/SettingsDialog.cpp`: `QDialogButtonBox(Ok | Cancel)` around line 103; rule test
  field `ruleTestInput_` (objectName `ruleTestInput`) around line 364; rule table `rules_`
  (`QTableWidget`, objectName `customRules`) around line 336.
- Qt behaviour: `QLineEdit` emits `returnPressed` then *ignores* the Return/Enter key event, so
  `QDialog::keyPressEvent` clicks the default button. `QAbstractItemView` also ignores
  Return/Enter when it is not editing. An open cell editor commits on Enter and does not close
  the dialog (keep that behaviour). Suggested fix: an event filter on `ruleTestInput_` and on
  `rules_` that accepts (eats) `Qt::Key_Return` / `Qt::Key_Enter` key presses; for the table you
  may instead start editing the current cell. Other fields keep the standard Enter = OK.
- The settings file path is `%APPDATA%\AutoAnonymizer\settings.ini`, computed from the `APPDATA`
  environment variable on every call (`AppSettings::filePath()` in `src/common/AppSettings.cpp`).
  A missing file = defaults.
- `python/compare_detection.py` line ~48 runs
  `subprocess.run([str(exe), "--detect-json", str(src), "--no-ai"], capture_output=True, timeout=600)`.
- The user's real settings on this machine currently have `ip_address` and `hostname` unchecked
  and `padding=0`: running the script unchanged reproduces the failure (C++ 4 boxes vs Python 7
  on `terminal.png`). Do not edit that settings file.

## Steps (commit after each)

1. Settings dialog: Enter/Return in `ruleTestInput_` and in `rules_` (not editing) no longer
   closes the dialog. Add Qt Test cases to the existing settings test (`tests/settings/`):
   show the dialog, focus the field, `QTest::keyClick(..., Qt::Key_Return)` and
   `Qt::Key_Enter`, check the dialog is still visible and `result()` is not `Accepted`; same for
   the table. Keep one case proving Enter in another field (e.g. the Ollama host field) still
   accepts the dialog, so the default button behaviour stays elsewhere.
2. `python/compare_detection.py`: run the CLI with a copy of `os.environ` where `APPDATA` points
   to a fresh empty `tempfile.TemporaryDirectory()` (removed afterwards). Mention this in the
   module docstring.

## Acceptance

- `powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .` → build OK, 0 warnings,
  all 15 tests pass (`test_settings` with the new cases).
- `py -3.13 python/compare_detection.py` → `PARITY OK` with the user's customised settings
  file in place (do not set `APPDATA` yourself in the shell).
- If linking fails with `LNK1102: out of memory`, set `$env:CMAKE_BUILD_PARALLEL_LEVEL='4'` first.

## Report

At most 15 lines: commit hashes, test names with pass/fail, parity result, open issues, changes
needed outside your ownership. No code, no narration.
