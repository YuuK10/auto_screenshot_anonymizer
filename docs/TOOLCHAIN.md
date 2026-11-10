# Toolchain — what was installed and how to remove it

Everything installed on the development machine for this project, logged at install time.
Each entry gives the exact uninstall command. Run the uninstall commands in PowerShell.

Machine: Windows 11 Home 10.0.26200. Snapshot of `winget list` taken before the first install;
the diff after install is the list below (nothing else was added).

## Installed on 2026-11-10

| # | Item | Source / id | Version | Location | Size |
|---|---|---|---|---|---|
| 1 | Visual Studio Build Tools 2022 (workload `Microsoft.VisualStudio.Workload.VCTools` + recommended components: MSVC, CMake tools, Windows SDK) | winget `Microsoft.VisualStudio.2022.BuildTools` | 17.14.44 (MSVC toolset 14.44.35207) | `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` | ≈ 3.3 GB |
| 2 | Windows SDK (installed by #1) | winget `Microsoft.WindowsSDK.10.0.26100` | 10.0.26100.7705 | `C:\Program Files (x86)\Windows Kits\10` | ≈ 1.7 GB |
| 3 | Windows SDK AddOn (installed by #1) | ARP `{13D2A7A2-1B42-4C03-8F0F-697991259AEE}` | 10.1.0.0 | — | small |
| 4 | vs_CoreEditorFonts (installed by #1) | ARP `{1851460E-0E63-4117-B5BA-25A2F045801B}` | 17.7.40001 | — | small |
| 5 | Visual Studio Installer (installed by #1) | ARP `{6F320B93-EE3C-4826-85E0-ADF79F8D4C61}` | 4.12.34.54489 | `C:\Program Files (x86)\Microsoft Visual Studio\Installer` | ≈ 0.1 GB |
| 6 | CMake (user scope) | winget `Kitware.CMake` | 4.4.4 | `%LOCALAPPDATA%\Microsoft\WinGet\Packages\Kitware.CMake_Microsoft.Winget.Source_8wekyb3d8bbwe\` | ≈ 0.1 GB |
| 7 | Ninja | winget `Ninja-build.Ninja` | 1.13.2 | `%LOCALAPPDATA%\Microsoft\WinGet\Packages\Ninja-build.Ninja_Microsoft.Winget.Source_8wekyb3d8bbwe\` | < 1 MB |
| 8 | vcpkg (git clone + `bootstrap-vcpkg.bat -disableMetrics`) | https://github.com/microsoft/vcpkg, commit `19e7a138440f005fea23d92b19df87f8040e66c1` | tool 2026-10-29 | `%USERPROFILE%\vcpkg` | ≈ 0.15 GB (grows with downloads/buildtrees) |
| 9 | vcpkg binary cache and downloads (created by vcpkg builds) | — | — | `%LOCALAPPDATA%\vcpkg` (archives = cached built packages) | several GB after the Qt build |

### Environment changes

| Change | Value | Made by |
|---|---|---|
| User env var `VCPKG_ROOT` | `%USERPROFILE%\vcpkg` | manual (`[Environment]::SetEnvironmentVariable`) |
| User `PATH` entry | `...\WinGet\Packages\Kitware.CMake_...\cmake-4.4.4-windows-x86_64\bin` | winget (#6) |
| User `PATH` entry | `...\WinGet\Packages\Ninja-build.Ninja_...` | winget (#7) |
| winget command aliases `cmake`, `cpack`, `ctest`, `ninja` | `%LOCALAPPDATA%\Microsoft\WinGet\Links` | winget (#6, #7) |

## Uninstall (reverse order)

```powershell
# 9 + 8: vcpkg, its cache and its environment variable
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\vcpkg"
Remove-Item -Recurse -Force "$env:USERPROFILE\vcpkg"
[Environment]::SetEnvironmentVariable('VCPKG_ROOT', $null, 'User')

# 7, 6: Ninja and CMake (winget also removes their PATH entries and aliases)
winget uninstall --id Ninja-build.Ninja --exact
winget uninstall --id Kitware.CMake --exact

# 1: Build Tools (UAC prompt). Removes MSVC and the components it installed.
winget uninstall --id Microsoft.VisualStudio.2022.BuildTools --exact

# 2, 3, 4: leftovers Build Tools may keep. Check with `winget list` and remove if still present.
winget uninstall --id Microsoft.WindowsSDK.10.0.26100 --exact
winget uninstall --id "ARP\Machine\X86\{13D2A7A2-1B42-4C03-8F0F-697991259AEE}"
winget uninstall --id "ARP\Machine\X86\{1851460E-0E63-4117-B5BA-25A2F045801B}"

# 5: Visual Studio Installer (last, only when no other Visual Studio product remains)
winget uninstall --id "ARP\Machine\X64\{6F320B93-EE3C-4826-85E0-ADF79F8D4C61}"
```

Project-local files (not installed system-wide): the repository's `build/` folder (contains
`vcpkg_installed/` and build outputs) can be deleted at any time; it is in `.gitignore`.

## Notes

- vcpkg triplet: `x64-windows-static-release` (overlay in `triplets/`): static libraries, static
  CRT (/MT), release only. Build the app as `Release` or `RelWithDebInfo`, never `Debug`.
  It is used as both target and host triplet (`--host-triplet`), see `docs/PLAN.md` §9.
- The first, failed vcpkg run (default host triplet) left extra packages for `x64-windows` in
  the binary cache (`%LOCALAPPDATA%\vcpkg\archives`) and in `%USERPROFILE%\vcpkg\buildtrees`;
  they are removed with those folders.
- vcpkg downloads its own copies of some tools (e.g. a pinned CMake, 7-Zip, PowerShell Core)
  into `%USERPROFILE%\vcpkg\downloads`; they are removed with the vcpkg folder.
