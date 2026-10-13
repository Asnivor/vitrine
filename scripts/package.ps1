# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

<#
.SYNOPSIS
  Build a Release and make the portable folder (dist/) and its ZIP (build/win-msvc-release/packages/).

.DESCRIPTION
  Runs build.ps1 for the release preset (with its tests unless -NoTest), installs it into
  dist/vitrine-<version>-windows-amd64/, then zips that with CPack. The folder holds vitrine.exe and
  vitrine-cli.exe with ui/, sounds/, firmware/, the MSVC runtime DLLs and the licences beside them:
  copy it anywhere and run vitrine.exe. Vitrine is portable: it keeps its settings, states, movies and
  artwork in userdata/ beside vitrine.exe.

  The build folder itself (build/win-msvc-release/src/frontend) is not portable: it reads ui/ and the
  rest from the source tree.

  Re-running keeps any userdata/ already in the dist folder.

.EXAMPLE
  ./scripts/package.ps1
  ./scripts/package.ps1 -NoTest
  ./scripts/package.ps1 -NoTest -NoZip
#>
param(
  [switch]$NoTest,
  [switch]$NoZip
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$preset = 'win-msvc-release'
$build = Join-Path $repo "build/$preset"

& (Join-Path $PSScriptRoot 'build.ps1') -Preset $preset -NoTest:$NoTest

$cmakeBin = Join-Path $env:ProgramFiles 'CMake\bin'
$cmake = Join-Path $cmakeBin 'cmake.exe'
$cpack = Join-Path $cmakeBin 'cpack.exe'
if (-not (Test-Path $cmake)) { $cmake = 'cmake'; $cpack = 'cpack' }

# the package name CPack uses, so the folder and the ZIP match
$name = (Select-String -Path (Join-Path $build 'CPackConfig.cmake') -Pattern 'set\(CPACK_PACKAGE_FILE_NAME "([^"]+)"').Matches[0].Groups[1].Value
$dist = Join-Path $repo "dist/$name"

if (Test-Path $dist) {
  Get-ChildItem $dist | Where-Object Name -ne 'userdata' | Remove-Item -Recurse -Force
}
& $cmake --install $build --prefix $dist
if ($LASTEXITCODE) { throw "cmake --install failed ($LASTEXITCODE)" }
Write-Host "Portable folder: $dist"

if (-not $NoZip) {
  Push-Location $build
  try {
    & $cpack --config CPackConfig.cmake
    if ($LASTEXITCODE) { throw "cpack failed ($LASTEXITCODE)" }
  } finally {
    Pop-Location
  }
}
