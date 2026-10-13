# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

<#
.SYNOPSIS
  Build a Release and package it as a portable ZIP (build/win-msvc-release/packages/).

.DESCRIPTION
  Runs build.ps1 for the release preset (with its tests unless -NoTest), then CPack. The ZIP holds
  vitrine.exe and vitrine-cli.exe with ui/, firmware/ and the licences beside them. Put an empty
  portable.txt next to vitrine.exe to keep settings in that folder instead of the user profile.

.EXAMPLE
  ./scripts/package.ps1
  ./scripts/package.ps1 -NoTest
#>
param(
  [switch]$NoTest
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$preset = 'win-msvc-release'

& (Join-Path $PSScriptRoot 'build.ps1') -Preset $preset -NoTest:$NoTest

$cpack = Join-Path $env:ProgramFiles 'CMake\bin\cpack.exe'
if (-not (Test-Path $cpack)) { $cpack = 'cpack' }
Push-Location (Join-Path $repo "build/$preset")
try {
  & $cpack --config CPackConfig.cmake
  if ($LASTEXITCODE) { throw "cpack failed ($LASTEXITCODE)" }
} finally {
  Pop-Location
}
