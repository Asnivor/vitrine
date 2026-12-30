# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

<#
.SYNOPSIS
  Configure, build and (optionally) test Vitrine on Windows with MSVC + Ninja.

.DESCRIPTION
  MSVC with the Ninja generator needs the Visual Studio developer environment (cl.exe, the Windows
  SDK, etc. on PATH). This script enters it for the newest VS install that has the C++ tools,
  then runs the CMake preset. Running from an already-open "Developer PowerShell" also works;
  the environment is simply entered again.

.EXAMPLE
  ./scripts/build.ps1                         # win-msvc-debug: configure + build + test
  ./scripts/build.ps1 -Preset win-msvc-release
  ./scripts/build.ps1 -NoTest
#>
param(
  [string]$Preset = 'win-msvc-debug',
  [string]$Target,  # build only this target (implies -NoTest)
  [switch]$NoTest
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

if (-not $env:VCPKG_ROOT) {
  $env:VCPKG_ROOT = [Environment]::GetEnvironmentVariable('VCPKG_ROOT', 'User')
}
if (-not $env:VCPKG_ROOT -or -not (Test-Path $env:VCPKG_ROOT)) {
  throw 'VCPKG_ROOT is not set or does not exist. See docs/development.md "Build and test".'
}

$vsInstaller = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
$vswhere = Join-Path $vsInstaller 'vswhere.exe'
# VsDevCmd's own scripts invoke vswhere by name, so it must be on PATH.
$env:PATH = "$vsInstaller;$env:PATH"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio install with the C++ x64 tools was found.' }

Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null

# Prefer the standalone CMake/Ninja over the copies bundled with Visual Studio.
$env:PATH = "$env:ProgramFiles\CMake\bin;$env:LOCALAPPDATA\Microsoft\WinGet\Links;$env:PATH"

Push-Location $repo
try {
  cmake --preset $Preset
  if ($LASTEXITCODE) { throw "configure failed ($LASTEXITCODE)" }
  if ($Target) {
    cmake --build --preset $Preset --target $Target
    $NoTest = $true
  } else {
    cmake --build --preset $Preset
  }
  if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
  if (-not $NoTest) {
    ctest --preset $Preset
    if ($LASTEXITCODE) { throw "tests failed ($LASTEXITCODE)" }
  }
}
finally {
  Pop-Location
}
