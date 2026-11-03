// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/analysis/tape_protection.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::devices {

const char* tape_protection_name(TapeProtection scheme) {
  switch (scheme) {
    case TapeProtection::None: return "None (or unknown)";
    case TapeProtection::StandardRom: return "Standard ROM loader";
    case TapeProtection::Speedlock: return "Speedlock";
    case TapeProtection::Alkatraz: return "Alkatraz";
    case TapeProtection::Bleepload: return "Bleepload";
    case TapeProtection::DigitalIntegration: return "Digital Integration";
    case TapeProtection::SearchLoader: return "Search Loader (MultiLoad)";
    case TapeProtection::PaulOwens: return "Paul Owens Protection System";
    case TapeProtection::Dinaload: return "Dinaload";
    case TapeProtection::Ftl: return "FTL / Gargoyle";
    case TapeProtection::Zydroload: return "Zydroload";
    case TapeProtection::Novaload: return "Novaload";
    case TapeProtection::Gremlin: return "Gremlin 1";
    case TapeProtection::Gremlin2: return "Gremlin 2";
    case TapeProtection::Micromega: return "Micromega";
    case TapeProtection::TheEdge: return "The Edge";
    case TapeProtection::SoftwareProjects: return "Software Projects";
    case TapeProtection::Microprose: return "Microprose";
    case TapeProtection::Sentient: return "Sentient";
    case TapeProtection::RollerCoaster: return "Roller Coaster";
    case TapeProtection::Haxpoc: return "Haxpoc-Lock";
    case TapeProtection::Rqfl: return "Really Quite Fast Loader (RQFL)";
    case TapeProtection::Edos: return "EDOS";
    case TapeProtection::Moonlighter: return "Moonlighter";
    case TapeProtection::ZetaLoad: return "ZetaLoad (RAMSOFT)";
    case TapeProtection::Players: return "Players";
    case TapeProtection::PowerLoad: return "Power-Load";
    case TapeProtection::EliteUniLoader: return "Elite Uni-Loader";
    case TapeProtection::SoftLock: return "SoftLock";
    case TapeProtection::Cassys: return "Cassys";
    case TapeProtection::Flashload: return "Flashload";
    case TapeProtection::LaserLoad: return "Laser Load";
    case TapeProtection::Ricochet: return "Ricochet";
    case TapeProtection::HexagonK7: return "Hexagon";
    case TapeProtection::Loriciels: return "Loriciels";
    case TapeProtection::OperaSoft: return "Opera Soft";
    case TapeProtection::MbcK7: return "MBC";
    case TapeProtection::Unilode: return "Unilode";
  }
  return "None (or unknown)";
}

namespace {

using T = TapeProtection;
using Bytes = std::vector<std::uint8_t>;

bool near(int a, int b) { return a > 0 && b > 0 && std::abs(a - b) <= 30; }

bool contains(const Bytes& d, std::initializer_list<std::uint8_t> pattern) {
  if (d.size() < pattern.size()) {
    return false;
  }
  for (std::size_t i = 0; i + pattern.size() <= d.size(); ++i) {
    std::size_t j = 0;
    for (const auto p : pattern) {
      if (d[i + j] != p) {
        break;
      }
      ++j;
    }
    if (j == pattern.size()) {
      return true;
    }
  }
  return false;
}

bool contains_ascii(const Bytes& d, std::string_view s) {
  if (d.size() < s.size()) {
    return false;
  }
  for (std::size_t i = 0; i + s.size() <= d.size(); ++i) {
    std::size_t j = 0;
    while (j < s.size() && d[i + j] == static_cast<std::uint8_t>(s[j])) {
      ++j;
    }
    if (j == s.size()) {
      return true;
    }
  }
  return false;
}

// How many times the block opens with the same byte.
int lead_in_run(const Bytes& d, std::uint8_t value) {
  int n = 0;
  while (static_cast<std::size_t>(n) < d.size() && d[static_cast<std::size_t>(n)] == value) {
    ++n;
  }
  return n;
}

// The pilot tone's pulse width: a run of at least 256 near-equal pulses (of over 100 T-states), else 0.
int pilot_pulse_width(const TapeBlock& b) {
  if (b.periods.size() < 256) {
    return 0;
  }
  int run_value = 0, run_length = 0;
  for (const int v : b.periods) {
    if (v > 0 && near(v, run_value)) {
      ++run_length;
    } else {
      run_value = v;
      run_length = 1;
    }
    if (run_length >= 256 && run_value > 100) {
      return run_value;
    }
  }
  return 0;
}

// The longest run of pulses near a width (a pilot tone of it), so a scheme can be told by its pilot's length.
int pilot_pulse_count(const TapeBlock& b, int width) {
  int best = 0, run = 0;
  for (const int v : b.periods) {
    if (near(v, width)) {
      ++run;
      best = std::max(best, run);
    } else {
      run = 0;
    }
  }
  return best;
}

bool is_data_block(TapeBlockType t) {
  return t == TapeBlockType::TurboSpeedData || t == TapeBlockType::PureData || t == TapeBlockType::GeneralizedData;
}

// The block's two commonest pulse widths between 200 and 2000 T-states (to the nearest 20), the bit-0 and
// bit-1 pulses, shorter first. (A Spectrum bit is two equal pulses.) Ties go to the width met first.
std::pair<int, int> bit_cells(const TapeBlock& b) {
  std::vector<std::pair<int, int>> tally;  // (width, count) in the order first met
  for (const int v : b.periods) {
    if (v > 200 && v < 2000) {
      const int k = (v + 10) / 20 * 20;
      bool found = false;
      for (auto& [width, count] : tally) {
        if (width == k) {
          ++count;
          found = true;
          break;
        }
      }
      if (!found) {
        tally.emplace_back(k, 1);
      }
    }
  }
  int a = 0, an = 0, bb = 0, bn = 0;
  for (const auto& [width, count] : tally) {
    if (count > an) {
      bb = a;
      bn = an;
      a = width;
      an = count;
    } else if (count > bn) {
      bb = width;
      bn = count;
    }
  }
  return a <= bb ? std::pair{a, bb} : std::pair{bb, a};
}

bool has_pulse_near(const TapeBlock& b, int target) {
  for (const int v : b.periods) {
    if (near(v, target)) {
      return true;
    }
  }
  return false;
}

// The CPC's own schemes, most specific evidence first: strings, then byte signatures, then the pulses
// (which, the detector being shared, could in principle match a Spectrum tape). The pilot's length tells
// most apart: 4095 pulses is the CPC firmware at 1000 baud, about 5110 the firmware at 2000 baud and
// Cassys, 3220 Laser Load, about 2943 Hexagon, 8448 Ricochet, 7000 Flashload, and 142 Alkatraz.
TapeProtection detect_cpc(std::span<const TapeBlock> blocks) {
  for (const auto& b : blocks) {
    const auto& d = b.data;
    if (d.size() < 8) {
      continue;
    }
    if (contains_ascii(d, "CASSYS CASSETTE PROTECTION SYSTEM")) {
      return T::Cassys;
    }
    if (contains_ascii(d, "Laser Load Cassette")) {
      return T::LaserLoad;
    }
    if (contains_ascii(d, "COPYRIGHT SEARCH 19")) {
      return T::SearchLoader;
    }
    if (contains_ascii(d, "Jarry et Loriciels")) {
      return T::Loriciels;
    }
    if (contains_ascii(d, "F.Sol - Tous droits")) {
      return T::MbcK7;
    }
    // Hexagon announces each part with a 13-byte header: AA B8, a counter counting down, and &7D at 9.
    if (d.size() == 13 && d[0] == 0xAA && d[1] == 0xB8 && d[9] == 0x7D) {
      return T::HexagonK7;
    }
  }

  // A Pure Data block has no pilot or sync, so the loader locks onto a run of one byte at the block's
  // head instead; which byte tells the scheme.
  for (const auto& b : blocks) {
    if (b.type != TapeBlockType::PureData) {
      continue;
    }
    const auto& d = b.data;
    if (lead_in_run(d, 0xAA) >= 16 || lead_in_run(d, 0x55) >= 16) {
      // Opera Soft and MBC both lead in with &AA. MBC's has a Pure Tone block before it, whose pulse width
      // is the decryption key.
      for (const auto& t : blocks) {
        if (t.type == TapeBlockType::PureTone && pilot_pulse_count(t, pilot_pulse_width(t)) >= 800) {
          return T::MbcK7;
        }
      }
      return T::OperaSoft;
    }
    if (lead_in_run(d, 0x20) >= 200 || lead_in_run(d, 0x10) >= 200) {
      return T::Unilode;
    }
  }

  for (const auto& b : blocks) {
    if (!is_data_block(b.type)) {
      continue;
    }
    if (const int n = pilot_pulse_count(b, 2290); n >= 8000 && n <= 8800) {
      return T::Ricochet;
    }
    if (const int n = pilot_pulse_count(b, 1416); n >= 6500 && n <= 7500) {
      return T::Flashload;
    }
    if (const int n = pilot_pulse_count(b, 2315); n >= 2700 && n <= 3200) {
      return T::HexagonK7;
    }
    // Alkatraz's pilot is about 142 pulses (94 ms), far below pilot_pulse_width's 256.
    if (const int n = pilot_pulse_count(b, 2309); n >= 110 && n <= 190 && b.data.size() > 20000) {
      return T::Alkatraz;
    }
  }
  return T::None;
}

} // namespace

TapeProtection detect_tape_protection(std::span<const TapeBlock> blocks) {
  if (blocks.empty()) {
    return T::None;
  }

  bool novaload = false, call5e7 = false, edge_reloc = false, sp_reloc = false, bleep = false, search = false,
       microprose = false, rollercoaster = false, rqfl = false, zydro = false, zeta = false;
  for (const auto& b : blocks) {
    const auto& d = b.data;
    if (d.size() < 4) {
      continue;
    }
    novaload = novaload || contains_ascii(d, "PSS NOVALOAD");
    call5e7 = call5e7 || contains(d, {0xCD, 0xE7, 0x05});                                     // CALL &05E7, the ROM's edge routine
    edge_reloc = edge_reloc || contains(d, {0x11, 0x00, 0xFF, 0x01, 0x00, 0x01, 0xED, 0xB0});  // the loader moved to &FF00 (The Edge)
    sp_reloc = sp_reloc || contains(d, {0x31, 0x01, 0xFF});                                   // LD SP,&FF01 (Software Projects)
    search = search || contains(d, {0xDB, 0xFE, 0xA9, 0xE6, 0x40});                            // IN A,(&FE); XOR C; AND &40 (bit 6)
    bleep = bleep || contains(d, {0x32, 0x15, 0xFF});                                         // LD (&FF15),A, self-modifying
    microprose = microprose || contains(d, {0xDD, 0x21, 0x03, 0xF8, 0xFD, 0x21, 0x00, 0x60});  // LD IX,&F803; LD IY,&6000
    rollercoaster = rollercoaster || contains(d, {0xD3, 0xFE, 0xDB, 0xFE, 0xE6, 0x20});        // OUT (&FE),A; IN A,(&FE); AND &20
    rqfl = rqfl || contains(d, {0x21, 0x00, 0x58, 0x11, 0x01, 0x58, 0x01, 0xFF, 0x02, 0xED, 0xB0});  // clearing the attributes
    zydro = zydro || contains(d, {0xFB, 0xED, 0x4D, 0xFB, 0xE1, 0xC9});                        // an IM 2 handler: EI; RETI; EI; POP HL; RET
    zeta = zeta || contains(d, {0x10, 0xFF, 0x02, 0x00, 0x80});                                // ZetaLoad's table
  }

  // the CPC's schemes, which mostly sign themselves
  if (const auto cpc = detect_cpc(blocks); cpc != T::None) {
    return cpc;
  }

  // plaintext code, most specific first
  if (novaload) return T::Novaload;
  if (zeta) return T::ZetaLoad;
  if (microprose) return T::Microprose;
  if (rqfl) return T::Rqfl;
  if (rollercoaster) return T::RollerCoaster;
  if (zydro) return T::Zydroload;
  if (call5e7 && edge_reloc) return T::TheEdge;
  if (call5e7 && sp_reloc) return T::SoftwareProjects;
  if (search) return T::SearchLoader;
  if (bleep) return T::Bleepload;

  // Speedlock before Alkatraz: their bits are almost the same (555/1110 and 560/1120), but only Speedlock
  // has its composite sync, either a Pure Tone of about 2100 T-states or a Pulse Sequence with the
  // 1420 T-state pulse in the middle (neither a standard sync nor a bit).
  for (const auto& b : blocks) {
    if (b.type == TapeBlockType::PureTone && pilot_pulse_count(b, 2100) >= 100) {
      return T::Speedlock;
    }
    if (b.type == TapeBlockType::PulseSequence && has_pulse_near(b, 1420)) {
      return T::Speedlock;
    }
  }
  // Speedlock also splits the load into many small blocks (140 to 565 in real dumps), where Alkatraz and
  // Players, with the same bits, use a handful.
  if (blocks.size() > 64) {
    for (const auto& b : blocks) {
      if (is_data_block(b.type)) {
        const auto [bit0, bit1] = bit_cells(b);
        if (near(bit0, 560) && near(bit1, 1120)) {
          return T::Speedlock;
        }
      }
    }
  }

  // The flag byte: encryption can't hide it, and one other than &00 or &FF can't be on a ROM block.
  // (FTL's flag &99 block is at standard speed on some dumps, so every block is looked at.)
  bool f84 = false, f21 = false, f80 = false, f81 = false, f82 = false;
  for (const auto& b : blocks) {
    const auto& d = b.data;
    if (d.size() <= 64) {
      continue;
    }
    const auto flag = d[0];
    const auto [bit0, bit1] = bit_cells(b);
    if (flag == 0x99 && bit1 > 1200) return T::Ftl;
    if (flag == 0x98 && bit1 > 1200) return T::PaulOwens;  // (the loader's &98 is the block's flag)
    if (flag == 0xFD && b.type == TapeBlockType::PureData) return T::DigitalIntegration;
    if (flag == 0x07 && bit1 >= 1300 && bit1 <= 1360) return T::Novaload;
    // Power-Load's and Elite's Uni-Loader's flags, taken together so that one encrypted flag can't match
    f84 = f84 || flag == 0x84;
    f21 = f21 || flag == 0x21;
    f80 = f80 || flag == 0x80;
    f81 = f81 || flag == 0x81;
    f82 = f82 || flag == 0x82;
  }
  if (f84 && f21) return T::PowerLoad;
  if (f80 && f81 && f82) return T::EliteUniLoader;

  // The turbo blocks' bits. Fast bits are shared, so the flag breaks the ties: Players' is &00, Alkatraz's
  // never is.
  for (const auto& b : blocks) {
    if (!is_data_block(b.type)) {
      continue;
    }
    const std::uint8_t flag = b.data.empty() ? 0 : b.data[0];
    const auto [bit0, bit1] = bit_cells(b);
    if (call5e7 && near(bit0, 465) && near(bit1, 930)) return T::Gremlin;
    if (b.type == TapeBlockType::PureData && near(bit0, 680) && near(bit1, 1340)) return T::SoftLock;
    if (flag == 0x00 && near(bit0, 620) && near(bit1, 1240)) return T::Gremlin2;  // (Haxpoc's 620/1220 has &FF)
    if (flag == 0x00 && bit0 >= 555 && bit0 <= 605 && bit1 >= 1115 && bit1 <= 1205) return T::Players;
    if (flag != 0x00 && ((near(bit0, 560) && near(bit1, 1120)) || (near(bit0, 620) && near(bit1, 1060)))) {
      return T::Alkatraz;  // (or 720 Degrees' 620/1060)
    }
  }

  // the pilot's width, then its length at the standard width
  for (const auto& b : blocks) {
    if (near(pilot_pulse_width(b), 1739)) return T::Micromega;
  }
  for (const auto& b : blocks) {
    const int n = pilot_pulse_count(b, 2168);
    if (n >= 8188 && n <= 8199) return T::Edos;
    if (n >= 6885 && n <= 6940) return T::Moonlighter;
  }

  // a tape of standard-speed blocks alone loads through the ROM
  bool any_data = false, all_standard = true;
  for (const auto& b : blocks) {
    switch (b.type) {
      case TapeBlockType::StandardSpeedData: any_data = true; break;
      case TapeBlockType::TurboSpeedData:
      case TapeBlockType::PureData:
      case TapeBlockType::GeneralizedData:
      case TapeBlockType::CswRecording:
      case TapeBlockType::WavRecording:
      case TapeBlockType::DirectRecording:
      case TapeBlockType::PzxPulses:
      case TapeBlockType::PzxData:
        any_data = true;
        all_standard = false;
        break;
      default: break;
    }
  }
  return any_data && all_standard ? T::StandardRom : T::None;
}

} // namespace vitrine::devices
