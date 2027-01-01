# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

<#
.SYNOPSIS
  Build a Release and make the portable folder (dist/) and its ZIP (build/win-msvc-release/packages/).

.DESCRIPTION
  Runs build.ps1 for the release preset (with its tests unless -NoTest), installs it into
  dist/vitrine-<version>-windows-amd64/, then zips that with CPack. The folder holds vitrine.exe, vitrine-media.exe and
  vitrine-cli.exe with ui/, sounds/, firmware/, the MSVC runtime DLLs and the licences beside them:
  copy it anywhere and run vitrine.exe. Vitrine is portable: it keeps its settings, states, movies and
  artwork in userdata/ beside vitrine.exe.

  The build folder itself (build/win-msvc-release/src/frontend) is not portable: it reads ui/ and the
  rest from the source tree.

  Re-running keeps any userdata/ already in the dist folder.

  -Output also installs the same programs into build/output/, a folder for running Vitrine on this
  machine, with every firmware file in its userdata/firmware/: the bundled ROMs and the local-only ones
  from tests/data/local/firmware, as scripts/pack-firmware.ps1 packs them (it is run first, so
  dist/vitrine-firmware.zip is refreshed too). build/ is gitignored, so those ROMs are never committed.
  Re-running keeps build/output/userdata/ (settings, states, movies) and refreshes its firmware. Keep the
  local-only ROMs out of dist/: it is the folder to copy to other machines.

.EXAMPLE
  ./scripts/package.ps1
  ./scripts/package.ps1 -NoTest
  ./scripts/package.ps1 -NoTest -NoZip
  ./scripts/package.ps1 -NoTest -Output        # also build/output/, with every firmware file
#>
param(
  [switch]$NoTest,
  [switch]$NoZip,
  [switch]$Output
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

if ($Output) {
  & (Join-Path $PSScriptRoot 'pack-firmware.ps1') -Preset $preset
  & (Join-Path $PSScriptRoot 'pack-artwork.ps1') -Preset $preset
  $firmwareZip = Join-Path $repo 'dist/vitrine-firmware.zip'

  $out = Join-Path $repo 'build/output'
  if (Test-Path $out) {
    # A program running from here keeps its files open: they step aside under another name, so the new version still
    # goes in whole. What an earlier run left goes once nothing uses it.
    foreach ($old in Get-ChildItem $out | Where-Object Name -ne 'userdata') {
      try {
        Remove-Item -LiteralPath $old.FullName -Recurse -Force -ErrorAction Stop
      } catch {
        if ($old.Name -notlike '*.in-use-*') {
          Rename-Item -LiteralPath $old.FullName -NewName "$($old.Name).in-use-$(Get-Date -Format HHmmss)" -ErrorAction Stop
          Write-Warning "$($old.Name) is in use: close Vitrine and start it again for the new version."
        }
      }
    }
  }
  & $cmake --install $build --prefix $out
  if ($LASTEXITCODE) { throw "cmake --install failed ($LASTEXITCODE)" }

  $outFirmware = Join-Path $out 'userdata/firmware'
  New-Item -ItemType Directory -Force $outFirmware | Out-Null
  Expand-Archive -LiteralPath $firmwareZip -DestinationPath $outFirmware -Force

  $artworkZip = Join-Path $repo 'dist/vitrine-artwork.zip'
  if (Test-Path $artworkZip) {
    $outArtwork = Join-Path $out 'userdata/screen-artwork'
    New-Item -ItemType Directory -Force $outArtwork | Out-Null
    Expand-Archive -LiteralPath $artworkZip -DestinationPath $outArtwork -Force
  }

  # Every core's firmware should resolve there. The CLI has no default user firmware folder (the GUI uses
  # userdata/firmware beside vitrine.exe), so it is named.
  $report = & (Join-Path $out 'vitrine-cli.exe') firmware --firmware-dir $outFirmware
  $missing = @($report | Where-Object { $_ -cmatch ':\s+MISSING' })
  if ($missing.Count) {
    Write-Warning "build/output is missing required firmware:`n$($missing -join "`n")"
  }
  Write-Host "Run-from folder: $out (firmware: $outFirmware)"
}
