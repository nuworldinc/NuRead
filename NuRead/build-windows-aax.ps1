# Build NuRead for Windows WITH the AAX (Pro Tools native) target.
#
# Run on a Windows machine (or GitHub windows-2022 runner) with Visual
# Studio 2022 "Desktop development with C++" installed.
#
# Prerequisite: the Avid AAX SDK. It is Avid-confidential — it must NEVER be
# committed to this repo or uploaded anywhere public. This script expects it
# OUTSIDE the repo, pointed to by -AaxSdkPath or the AAX_SDK_PATH env var.
#
# Usage (PowerShell, from this folder):
#   .\build-windows-aax.ps1 -AaxSdkPath C:\SDKs\aax-sdk-2-10-0
#
# Output (Release):
#   build-windows\NuRead_artefacts\Release\VST3\NuRead.vst3
#   build-windows\NuRead_artefacts\Release\Standalone\NuRead.exe
#   build-windows\NuRead_artefacts\Release\AAX\NuRead.aaxplugin   (UNSIGNED)
#
# An unsigned .aaxplugin only loads in Pro Tools Developer. For Sonny's
# regular Pro Tools it must be PACE-signed (Eden tools, issued to NuWorld
# Inc. as publisher, via Avid — free; needs a physical iLok 2+).

param(
    [string]$AaxSdkPath = $env:AAX_SDK_PATH
)

$ErrorActionPreference = "Stop"

if (-not $AaxSdkPath) {
    throw "AAX_SDK_PATH is not set. Pass -AaxSdkPath <path to the Avid AAX SDK folder>."
}
if (-not (Test-Path "$AaxSdkPath\Interfaces\ACF")) {
    throw "AAX SDK not found at '$AaxSdkPath' (expected Interfaces\ACF under it)."
}

cmake -S . -B build-windows -G "Visual Studio 17 2022" -A x64 `
    -DNUREAD_BUILD_AAX=ON "-DAAX_SDK_PATH=$AaxSdkPath"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

cmake --build build-windows --config Release --target NuRead_VST3 NuRead_Standalone NuRead_AAX
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

Write-Host ""
Write-Host "Built:"
Write-Host "  build-windows\NuRead_artefacts\Release\VST3\NuRead.vst3"
Write-Host "  build-windows\NuRead_artefacts\Release\Standalone\NuRead.exe"
Write-Host "  build-windows\NuRead_artefacts\Release\AAX\NuRead.aaxplugin  (UNSIGNED - Pro Tools Developer only until PACE-signed)"
Write-Host ""
Write-Host "Install the unsigned AAX for testing in Pro Tools Developer by copying"
Write-Host "the whole NuRead.aaxplugin folder to:"
Write-Host "  C:\Program Files\Common Files\Avid\Audio\Plug-Ins"
