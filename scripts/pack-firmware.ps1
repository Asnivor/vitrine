# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Packs every firmware file Vitrine's cores declare, as this machine resolves them (the bundled firmware/
# and the local-only tests/data/local/firmware), into dist/vitrine-firmware.zip, for testing on another
# machine: unzip it into a build's userdata/firmware. The system media of tests/media/system-media.txt (a
# Spectrum Next's system card) go in too, under system-media/. dist/ is gitignored: the zip holds ROMs that must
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
$local = [System.IO.Path]::GetFullPath((Join-Path $root "tests/data/local/firmware"))
$bundled = [System.IO.Path]::GetFullPath((Join-Path $root "firmware"))

# Path.GetFullPath(path, base) and Path.GetRelativePath are .NET Core only; these work in Windows PowerShell 5.1
# too, so package.ps1 -Output can call this script.
function Resolve-UnderRoot([string]$path) {
  if ([System.IO.Path]::IsPathRooted($path)) { return [System.IO.Path]::GetFullPath($path) }
  return [System.IO.Path]::GetFullPath((Join-Path $root $path))
}
function Get-PathBelow([string]$base, [string]$full) {
  $prefix = $base.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
  if (-not $full.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "$full is not under $base"
  }
  return $full.Substring($prefix.Length)
}

# Each core's firmware and where it resolves: "core  id: status (user|bundled: path)"
$lines = & $cli firmware --firmware-dir $local
$stage = Join-Path ([System.IO.Path]::GetTempPath()) ("vitrine-firmware-" + [guid]::NewGuid())
New-Item -ItemType Directory -Force $stage | Out-Null
$manifest = @("# Vitrine firmware, packed $(Get-Date -Format 'yyyy-MM-dd HH:mm')", "# core  id  file  sha1", "")
$missing = @()
foreach ($line in $lines) {
  if ($line -match '^(\S+)\s+(\S+):\s+(.*?)\((user|bundled): (.+)\)\s*$') {
    $core, $id, $kind, $path = $Matches[1], $Matches[2], $Matches[4], $Matches[5]
    $full = Resolve-UnderRoot $path
    $base = if ($kind -eq "user") { $local } else { $bundled }
    $rel = Get-PathBelow $base $full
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
# The subchannel files of copy-protected PlayStation discs, which no core declares: found by the disc's serial number.
$subcode = @(Get-ChildItem -LiteralPath $local -Recurse -File -Include *.sbi, *.lsd)
foreach ($file in $subcode) {
  $dest = Join-Path $stage (Get-PathBelow $local $file.FullName)
  New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
  Copy-Item -LiteralPath $file.FullName -Destination $dest -Force
}
if ($subcode.Count) {
  $manifest += ""
  $manifest += "# and $($subcode.Count) subchannel files of protected PlayStation discs in psx/sbi"
}
# The system media of tests/media/system-media.txt: cards and disks a machine can't start properly without.
$mediaList = Join-Path $root "tests/media/system-media.txt"
$mediaRoot = [System.IO.Path]::GetFullPath((Join-Path $root "tests/data/local"))
$mediaCount = 0
if (Test-Path $mediaList) {
  $manifest += ""
  $manifest += "# system media (insert in the slot named): core  slot  file  sha1"
  foreach ($line in Get-Content -LiteralPath $mediaList) {
    if ($line -match '^(\S+)\s+(\S+)\s+(\S+)\s*:') {
      $core, $slot, $rel = $Matches[1], $Matches[2], $Matches[3]
      $full = Join-Path $mediaRoot $rel
      if (Test-Path -LiteralPath $full) {
        $name = "system-media/$core/$(Split-Path -Leaf $full)"
        $dest = Join-Path $stage $name
        New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
        Copy-Item -LiteralPath $full -Destination $dest -Force
        $sha = (Get-FileHash -Algorithm SHA1 -LiteralPath $full).Hash.ToLowerInvariant()
        $manifest += "# $core  $slot  $name  $sha"
        $mediaCount++
      } else {
        $manifest += "#   not found on this machine: $core  $slot  $rel"
      }
    }
  }
}
# UTF-8 without a BOM in both PowerShell 5.1 and 7
[System.IO.File]::WriteAllLines((Join-Path $stage "MANIFEST.txt"), [string[]]$manifest, (New-Object System.Text.UTF8Encoding $false))

$dist = Join-Path $root "dist"
New-Item -ItemType Directory -Force $dist | Out-Null
$zip = Join-Path $dist "vitrine-firmware.zip"
if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip
Remove-Item -LiteralPath $stage -Recurse -Force
$count = ($manifest | Where-Object { $_ -and -not $_.StartsWith("#") }).Count
Write-Host "wrote ${zip}: $count firmware files, $mediaCount system media$(if ($missing.Count) { ", $($missing.Count) missing (see MANIFEST.txt)" })"
