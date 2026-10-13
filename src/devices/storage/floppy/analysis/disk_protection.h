// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <string_view>

namespace vitrine::devices {

// A recognised +3 / CPC disk copy-protection or special format (None if nothing matched).
enum class DiskProtection {
  None,
  Speedlock,
  OperaSoft,
  LongTrack,
  Alkatraz,
  PaulOwens,
  Hexagon,
  ShadowOfTheBeast,
  RainbowArts,
  Kbi,
  Kbi19,
  Prehistorik,
  LogoProfessor,
  ElevenSector,
  DiscLoc,
  Wrm,
  Exopal,
  Armourloc,
  MeanProtection,
  DiscSys,
  Rubi,
  Pms,
  RemiHerbulot,
  Latis,
  StudioBDiscFormat,
  MicroKeySystem,
};

// Identifies well-known +3 and CPC disk protections and special formats from the disk's tracks, for
// reporting (the disk information panel, vitrine-cli disk-info). The flux model already reproduces
// what they rely on - deleted marks, odd IDs and sizes, weak data - so nothing depends on this. The
// signatures follow the documented on-disk fingerprints (SAMdisk, CPCWiki, the original ZXHawk
// detection), in the order the C# original checks them: signatures first, then catalogue-borne
// markers, then structure.
[[nodiscard]] DiskProtection detect_disk_protection(const FluxDisk& disk);
[[nodiscard]] std::string_view disk_protection_name(DiskProtection p);

} // namespace vitrine::devices
