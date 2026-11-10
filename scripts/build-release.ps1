<#
.SYNOPSIS
  Builds the distributable single-file exe: dist/AutoAnonymizer.exe.
.DESCRIPTION
  Runs tools/build.ps1 with preset 'release' in this PowerShell process (it loads the MSVC x64
  developer environment, configures and builds; full logs in build/release-*.log), copies the
  exe to dist/, prints its size and the DLLs it imports (dumpbin /dependents). The exe must
  import Windows system DLLs only: Qt, OpenCV and the CRT are linked statically.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1
  powershell -ExecutionPolicy Bypass -File scripts/build-release.ps1 -Reconfigure
#>
param([switch]$Reconfigure)
$ErrorActionPreference = 'Continue'  # native tools write to stderr; exit codes are checked
$root = Split-Path -Parent $PSScriptRoot

# Same MSVC/vcpkg/CMake setup as the development build.
$buildArgs = @{ Preset = 'release'; Target = 'AutoAnonymizer' }
if ($Reconfigure) { $buildArgs.Reconfigure = $true }
& (Join-Path $root 'tools\build.ps1') @buildArgs
if ($LASTEXITCODE -ne 0) { Write-Host 'Release build FAILED.'; exit 1 }

$exe = Join-Path $root 'build\release\bin\AutoAnonymizer.exe'
if (-not (Test-Path $exe)) { Write-Host "Missing $exe"; exit 1 }
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force $dist | Out-Null
$out = Join-Path $dist 'AutoAnonymizer.exe'
Copy-Item $exe $out -Force

$size = (Get-Item $out).Length
Write-Host ("Output: {0} ({1:N1} MB, {2:N0} bytes)" -f $out, ($size / 1MB), $size)

# Imported DLLs. Anything outside this list of system DLLs means a dependency is not static.
$dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
if (-not $dumpbin) { Write-Host 'dumpbin not found: MSVC environment not loaded.'; exit 1 }
$dlls = & $dumpbin.Source /nologo /dependents $out |
    ForEach-Object { $_.Trim() } | Where-Object { $_ -match '\.dll$' }
Write-Host 'Imported DLLs:'
$dlls | ForEach-Object { Write-Host "  $_" }

# A DLL counts as a system DLL when it is an API set (api-ms-*/ext-ms-*) or ships in System32
# (this includes icuuc.dll, the ICU that Windows 10 1903+ provides and Qt uses).
$system32 = Join-Path $env:SystemRoot 'System32'
$foreign = @($dlls | Where-Object {
    -not ($_ -match '^(api|ext)-ms-' -or (Test-Path (Join-Path $system32 $_)))
})
if ($foreign.Count -gt 0) {
    Write-Host "Non-system DLLs imported (expected none): $($foreign -join ', ')"
    exit 1
}
Write-Host 'OK: system DLLs only.'
exit 0
