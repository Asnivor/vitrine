// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <span>

namespace vitrine::devices {

// A recognised ZX Spectrum or CPC tape loading scheme or copy protection (None if nothing matched).
enum class TapeProtection {
  None,
  StandardRom,
  Speedlock,
  Alkatraz,
  Bleepload,
  DigitalIntegration,
  SearchLoader,
  PaulOwens,
  Dinaload,
  Ftl,
  Zydroload,
  Novaload,
  Gremlin,
  Gremlin2,
  Micromega,
  TheEdge,
  SoftwareProjects,
  Microprose,
  Sentient,
  RollerCoaster,
  Haxpoc,
  Rqfl,
  Edos,
  Moonlighter,
  ZetaLoad,
  Players,
  PowerLoad,
  EliteUniLoader,
  SoftLock,
  // The CPC's own. Alkatraz, Speedlock, Bleepload, Dinaload, Zydroload and Gremlin are on CPC tapes
  // too, so only the schemes found on the CPC alone are listed here.
  Cassys,
  Flashload,
  LaserLoad,
  Ricochet,
  HexagonK7,
  Loriciels,
  OperaSoft,
  MbcK7,
  Unilode,
};

// The scheme's name, for display ("Speedlock", "Paul Owens Protection System", "None (or unknown)").
[[nodiscard]] const char* tape_protection_name(TapeProtection scheme);

// Identifies a tape's loading scheme from its blocks, best effort and for display only: it never
// changes how a tape loads. The signals, most specific first:
// - strings and plaintext code the loader carries in its blocks ("CASSYS CASSETTE PROTECTION SYSTEM",
//   a relocator, a self-modifying store). Many loaders are encrypted on tape, so their poll loops
//   aren't there to match;
// - the data blocks' physical encoding, which can't be encrypted: their flag byte, the bit-0 and
//   bit-1 pulse widths, and the pilot tone's width and length;
// - a tape of standard-speed blocks only is the ROM loader.
[[nodiscard]] TapeProtection detect_tape_protection(std::span<const TapeBlock> blocks);

} // namespace vitrine::devices
