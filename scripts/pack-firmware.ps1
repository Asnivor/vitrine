# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Packs every firmware file Vitrine's cores declare, as this machine resolves them (the bundled firmware/
# and the local-only tests/data/local/firmware), into dist/vitrine-firmware.zip, for testing on another
# machine: unzip it into a build's userdata/firmware. dist/ is gitignored: the zip holds ROMs that must
# never be committed. Run it again whenever a core's firmware or the local ROMs change.
#
#   ./scripts/pack-firmware.ps1 [-Preset win-msvc-release]

param(
  [string]$Preset = "win-msvc-release"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$cli = Join-Path $root "build/$Preset/src/cli/vitrine-cli.exe"
if (-not (Test-Path $cli)) {
  throw "vitrine-cli not found at ${cli}: build $Preset first (./scripts/build.ps1 -Preset $Preset -NoTest)"
}
$local = Join-Path $root "tests/data/local/firmware"
$bundled = Join-Path $root "firmware"

# Each core's firmware and where it resolves: "core  id: status (user|bundled: path)"
$lines = & $cli firmware --firmware-dir $local
$stage = Join-Path ([System.IO.Path]::GetTempPath()) ("vitrine-firmware-" + [guid]::NewGuid())
New-Item -ItemType Directory -Force $stage | Out-Null
$manifest = @("# Vitrine firmware, packed $(Get-Date -Format 'yyyy-MM-dd HH:mm')", "# core  id  file  sha1", "")
$missing = @()
foreach ($line in $lines) {
  if ($line -match '^(\S+)\s+(\S+):\s+(.*?)\((user|bundled): (.+)\)\s*$') {
    $core, $id, $kind, $path = $Matches[1], $Matches[2], $Matches[4], $Matches[5]
    $full = [System.IO.Path]::GetFullPath($path, $root)
    $base = if ($kind -eq "user") { [System.IO.Path]::GetFullPath($local) } else { [System.IO.Path]::GetFullPath($bundled) }
    $rel = [System.IO.Path]::GetRelativePath($base, $full)
    $dest = Join-Path $stage $rel
    New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
    Copy-Item -LiteralPath $full -Destination $dest -Force
    $sha = (Get-FileHash -Algorithm SHA1 -LiteralPath $full).Hash.ToLowerInvariant()
    $manifest += "$core  $id  $($rel -replace '\\','/')  $sha"
  } elseif ($line -match '^(\S+)\s+(\S+):') {
    $missing += $line.Trim()
  }
}
if ($missing.Count -gt 0) {
  $manifest += ""
  $manifest += "# not found on this machine:"
  $manifest += ($missing | ForEach-Object { "#   $_" })
}
Set-Content -LiteralPath (Join-Path $stage "MANIFEST.txt") -Value $manifest -Encoding utf8

$dist = Join-Path $root "dist"
New-Item -ItemType Directory -Force $dist | Out-Null
$zip = Join-Path $dist "vitrine-firmware.zip"
if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip
Remove-Item -LiteralPath $stage -Recurse -Force
$count = ($manifest | Where-Object { $_ -and -not $_.StartsWith("#") }).Count
Write-Host "wrote ${zip}: $count firmware files$(if ($missing.Count) { ", $($missing.Count) missing (see MANIFEST.txt)" })"
