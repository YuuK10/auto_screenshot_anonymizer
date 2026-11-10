<#
.SYNOPSIS
  Configure, build and optionally test the C++ app with compact output.
.DESCRIPTION
  Loads the MSVC x64 developer environment (VS 2022 Build Tools), then runs CMake with the
  given preset. Full logs go to build/<preset>-build.log; only errors are printed.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools/build.ps1                       # configure + build
  powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Test 'test_common'   # + run matching tests
  powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Preset release
#>
param(
    [string]$Preset = 'default',
    [string]$Target = '',
    [string]$Test = '',
    [switch]$Reconfigure
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

# --- MSVC developer environment (once per process)
if (-not $env:VSCMD_VER) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'MSVC not found (see docs/TOOLCHAIN.md).' }
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
if (-not $env:VCPKG_ROOT) { $env:VCPKG_ROOT = Join-Path $env:USERPROFILE 'vcpkg' }
# winget-installed CMake/Ninja may not be on PATH in old shells; the VS-bundled ones also work.
foreach ($p in (Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -ErrorAction SilentlyContinue |
                Where-Object Name -match '^(Kitware\.CMake|Ninja-build\.Ninja)_')) {
    $bin = Get-ChildItem $p.FullName -Recurse -Include cmake.exe, ninja.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($bin -and ($env:PATH -notlike "*$($bin.DirectoryName)*")) { $env:PATH = "$($bin.DirectoryName);$env:PATH" }
}

New-Item -ItemType Directory -Force build | Out-Null
$cfgLog = "build/$Preset-configure.log"
$bldLog = "build/$Preset-build.log"

function Show-Errors($log, $what) {
    Write-Host "$what FAILED. Full log: $log"
    Select-String -Path $log -Pattern '(error|FAILED|CMake Error)' | Select-Object -First 25 | ForEach-Object { $_.Line }
    exit 1
}

if ($Reconfigure -or -not (Test-Path "build/$Preset/CMakeCache.txt")) {
    cmake --preset $Preset *> $cfgLog
    if ($LASTEXITCODE -ne 0) { Show-Errors $cfgLog 'Configure' }
    Write-Host "Configure OK"
}

$buildArgs = @('--build', "build/$Preset")
if ($Target) { $buildArgs += @('--target', $Target) }
cmake @buildArgs *> $bldLog
if ($LASTEXITCODE -ne 0) { Show-Errors $bldLog 'Build' }
$warn = (Select-String -Path $bldLog -Pattern 'warning C' | Measure-Object).Count
Write-Host "Build OK ($warn compiler warnings, see $bldLog)"

if ($Test) {
    ctest --test-dir "build/$Preset" -R $Test --output-on-failure *> "build/$Preset-test.log"
    $rc = $LASTEXITCODE
    Select-String -Path "build/$Preset-test.log" -Pattern '(Test +#|tests passed|FAIL|Failed|FAILED)' | ForEach-Object { $_.Line }
    exit $rc
}
