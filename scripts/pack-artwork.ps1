# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Packs the screen artwork of the local-only tests/data/local/artwork/mame (the backgrounds of LCD games, the Vectrex's
# overlays) into dist/vitrine-artwork.zip, for testing on another machine: unzip it into a build's
# userdata/screen-artwork. Of each game only the layout and the pictures that Vitrine shows go in (`vitrine-cli
# screen-artwork --pack`). dist/ is gitignored: the pictures are the makers' and must never be committed or published.
# What was packed before stays in build/artwork, so only changed files are read again.
#
#   ./scripts/pack-artwork.ps1 [-Preset win-msvc-release]

param(
  [string]$Preset = "win-msvc-release"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$cli = Join-Path $root "build/$Preset/src/cli/vitrine-cli.exe"
if (-not (Test-Path $cli)) {
  throw "vitrine-cli not found at ${cli}: build $Preset first (./scripts/build.ps1 -Preset $Preset -NoTest)"
}
$local = Join-Path $root "tests/data/local/artwork/mame"
if (-not (Test-Path $local)) {
  Write-Host "No screen artwork on this machine: nothing to pack."
  return
}
$stage = Join-Path $root "build/artwork"
New-Item -ItemType Directory -Force $stage | Out-Null
& $cli screen-artwork --screen-artwork-dir $local --pack $stage
if ($LASTEXITCODE) { throw "packing the artwork failed ($LASTEXITCODE)" }

$manifest = @("# Vitrine screen artwork, packed $(Get-Date -Format 'yyyy-MM-dd HH:mm')", "# core  game  title: file", "")
$manifest += & $cli screen-artwork --screen-artwork-dir $stage
[System.IO.File]::WriteAllLines((Join-Path $stage "MANIFEST.txt"), $manifest, (New-Object System.Text.UTF8Encoding($false)))

$dist = Join-Path $root "dist"
New-Item -ItemType Directory -Force $dist | Out-Null
$zip = Join-Path $dist "vitrine-artwork.zip"
# (The zip archives in it are packed already.)
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip -CompressionLevel NoCompression -Force
Write-Host ("Screen artwork: {0} ({1:N0} MB)" -f $zip, ((Get-Item $zip).Length / 1MB))
