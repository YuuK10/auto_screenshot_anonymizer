# Building AutoAnonymizer

AutoAnonymizer is a C++20 / Qt 6 Windows application built with CMake, Ninja, MSVC and vcpkg
(manifest mode). Everything is linked statically into one portable `AutoAnonymizer.exe`.
Design and decisions: [PLAN.md](PLAN.md).

## 1. Toolchain

Install once (exact versions, paths and uninstall commands are in [TOOLCHAIN.md](TOOLCHAIN.md)):

| Tool | Install |
|---|---|
| Visual Studio 2022 Build Tools (MSVC + Windows SDK) | `winget install --id Microsoft.VisualStudio.2022.BuildTools --override "--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --passive --wait"` (UAC prompt) |
| CMake | `winget install --id Kitware.CMake` |
| Ninja | `winget install --id Ninja-build.Ninja` |
| vcpkg | `git clone https://github.com/microsoft/vcpkg %USERPROFILE%\vcpkg`, then `%USERPROFILE%\vcpkg\bootstrap-vcpkg.bat -disableMetrics`, then set the user variable `VCPKG_ROOT=%USERPROFILE%\vcpkg` |
| Python 3.13 + `rapidocr` | Provides the three OCR models (and the reference implementation): `py -3.13 -m pip install -r python/requirements.txt` |

Optional, for AI detection at run time: [Ollama](https://ollama.com) with a vision model
(`ollama pull gemma4:e4b`).

## 2. Dependencies

`vcpkg.json` lists static, release-only packages (triplet `x64-windows-static-release`, an overlay
in `triplets/`, used as both target and host triplet):

- `qtbase` (gui, widgets, network, png, jpeg, concurrent, testlib, pcre2, ...)
- `qtimageformats` with only the `webp` feature (open and save `.webp`)
- `opencv4` without default features (core + imgproc)

The first configure builds them (static Qt takes 1–2 hours) and stores them in the vcpkg binary
cache `%LOCALAPPDATA%\vcpkg\archives`. Later configures, including in new git worktrees, restore
them in seconds ("Restored N package(s)" in `build/<preset>-configure.log`). If a configure starts
building `qtbase` again, see PLAN.md §9 (triplet line endings).

Downloaded at configure time (no vcpkg):

- ONNX Runtime 1.31.1 (`onnxruntime-win-x64-1.31.1.zip`, 83 MB, SHA-256 pinned in
  `src/detect/CMakeLists.txt`). Only `onnxruntime.dll` is used: it is embedded in the exe.

Copied at configure time:

- The RapidOCR models `PP-OCRv6_det_small.onnx`, `PP-OCRv6_rec_small.onnx` and
  `ch_ppocr_mobile_v2.0_cls_mobile.onnx`, from the cache variable `AA_RAPIDOCR_MODELS_DIR`
  (default: the environment variable `AA_RAPIDOCR_MODELS_DIR` when set, otherwise the
  `rapidocr/models` folder of the user's Python 3.13). Override with
  `cmake --preset default -DAA_RAPIDOCR_MODELS_DIR=C:/path/to/models`.

## 3. Build and test

Use the wrapper script. It loads the MSVC environment, configures on the first run, writes the
full logs to `build/<preset>-configure.log` / `build/<preset>-build.log` and prints only errors:

```powershell
powershell -ExecutionPolicy Bypass -File tools/build.ps1                      # configure (first time) + build
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test .              # build + every test
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test test_rules     # build + tests matching a regex
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Target AutoAnonymizer
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Reconfigure         # after editing CMake files or vcpkg.json
```

Presets (`CMakePresets.json`):

| Preset | Build type | Output |
|---|---|---|
| `default` | RelWithDebInfo | `build/default/bin/AutoAnonymizer.exe`, tests in `build/default/tests/` |
| `release` | Release | `build/release/bin/AutoAnonymizer.exe` |

`Debug` is not supported: the dependencies are release-only.

Tests are Qt Test executables registered with CTest. They run headless with the `minimal` Qt
platform plugin (set by `aa_add_test` in `tests/CMakeLists.txt`). Manual run:
`ctest --test-dir build/default -R <pattern> --output-on-failure`. The detection tests compare
against expected outputs of the Python code stored in `tests/golden/` (regenerate with
`py -3.13 python/make_golden.py`).

After a change to a `CMakeLists.txt`, check the test count printed by `-Test .`; when it did not
change as expected, run once with `-Reconfigure`.

## 4. Parity with the Python reference

```powershell
py -3.13 python/compare_detection.py
```

Runs the Python pipeline and `AutoAnonymizer.exe --detect-json <image> --no-ai` on every
`samples/*` image and reports the OCR text match rate and box IoU (target: ≥ 95 % identical lines,
IoU ≥ 0.9).

## 5. Release build

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1
```

Builds the `release` preset, copies the exe to `dist/AutoAnonymizer.exe` (not committed), prints
its size and `dumpbin /dependents`, and fails if the exe imports anything other than Windows
system DLLs (including the dynamic MSVC runtime). The result runs from any folder without
installation.

## 6. GitHub Actions (CI and releases)

| Workflow | Trigger | What it does |
|---|---|---|
| `.github/workflows/ci.yml` | every push to a branch, or by hand | Calls `build.yml`, then `test.yml` (the tests wait for the build so they reuse the dependencies it cached). On `main` every run completes; on other branches a newer push cancels the older run. |
| `.github/workflows/build.yml` | called, or by hand | `scripts/build-release.ps1`, uploads `dist/AutoAnonymizer.exe` as the artifact `AutoAnonymizer` (30 days). |
| `.github/workflows/test.yml` | called, or by hand | `tools/build.ps1 -Test .` (preset `default`, every CTest test), uploads the logs. |
| `.github/workflows/release.yml` | push of a tag `vX.Y.Z` | Checks the tag format and that the tagged commit is on `main` (warns when the tag differs from the CMake project version), builds, tests, then creates the GitHub release with `AutoAnonymizer.exe` and `AutoAnonymizer.exe.sha256`. |

The Windows jobs (`windows-2025` runner) use `.github/actions/setup-build`: a junction `C:a` to
the checkout (path length, PLAN.md §9), vcpkg cloned at the manifest `builtin-baseline`, the vcpkg
binary cache in `C:cpkg-archives` restored from the Actions cache, and the three RapidOCR models
downloaded from ModelScope (rapidocr 3.10.0 URLs) and checked by SHA-256 (no Python on the runner).
`.github/actions/save-vcpkg-cache` saves a new cache entry only when vcpkg built new packages, even
when the job failed. The first run builds Qt and OpenCV from source (1–3 hours, job timeout
6 hours); later runs restore them.

Publish a release:

```powershell
git tag v0.1.0
git push origin v0.1.0
```

## 7. Run-time files

| Path | Content |
|---|---|
| `%APPDATA%\AutoAnonymizer\settings.ini` | Settings (INI, written by the Settings dialog) |
| `%LOCALAPPDATA%\AutoAnonymizer\runtime\1.31.1\` | `onnxruntime.dll` extracted from the exe on first use (checked by SHA-256) |
| `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` value `AutoAnonymizer` | Only when "Start with Windows" is on |

Hidden command line for tests: `AutoAnonymizer.exe --detect-json <image> [--no-ai]` prints the OCR
lines and boxes as JSON and exits.
