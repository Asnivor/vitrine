// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/analysis/disk_protection.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

namespace {

using Sectors = std::vector<DecodedSector>;

Sectors decode(const FluxDisk& disk, int cylinder) {
  const auto t = disk.track(cylinder, 0);
  if (!t) {
    return {};
  }
  WeakBitRng rng(0);  // analysis only: any weak bits read one fixed way
  return mfm_format::decode_sectors(*t, rng);
}

std::uint8_t lower(std::uint8_t b) { return b >= 'A' && b <= 'Z' ? static_cast<std::uint8_t>(b + 32) : b; }

// The case-insensitive form earns its keep: Mean Protection System signs itself in lower case on GFL
// Championship Football and upper case on La Trilogie Du Temple D'Apshai.
bool contains_ascii(std::span<const std::uint8_t> data, std::string_view s, bool ignore_case = false) {
  if (data.size() < s.size()) {
    return false;
  }
  for (std::size_t i = 0; i + s.size() <= data.size(); ++i) {
    std::size_t j = 0;
    for (; j < s.size(); ++j) {
      auto a = data[i + j];
      auto b = static_cast<std::uint8_t>(s[j]);
      if (ignore_case) {
        a = lower(a);
        b = lower(b);
      }
      if (a != b) {
        break;
      }
    }
    if (j == s.size()) {
      return true;
    }
  }
  return false;
}

bool ascii_at(std::span<const std::uint8_t> data, std::size_t offset, std::string_view s) {
  if (offset + s.size() > data.size()) {
    return false;
  }
  return std::equal(s.begin(), s.end(), data.begin() + static_cast<std::ptrdiff_t>(offset),
                    [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; });
}

bool any_sector_contains(const Sectors& t, std::string_view needle, bool ignore_case) {
  return std::ranges::any_of(t, [&](const DecodedSector& s) { return contains_ascii(s.data, needle, ignore_case); });
}

int lowest_id(const Sectors& t) {
  int low = 0xFF;
  for (const auto& s : t) {
    low = std::min<int>(low, s.r);
  }
  return low;
}

bool is_alpha(std::uint8_t b) { return (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z'); }

// Rainbow Arts: a 9-sector track with the non-standard sector id 198 carrying a data CRC error.
bool is_rainbow_arts(const Sectors& t) {
  return t.size() == 9 && std::ranges::any_of(t, [](const DecodedSector& s) { return s.r == 198 && !s.data_crc_ok; });
}

// KBI: a 10-sector track whose last, 256-byte, sector has a data CRC error and starts "Kxx".
bool is_kbi(const Sectors& t) {
  if (t.size() != 10) {
    return false;
  }
  const auto& last = t.back();
  return last.n == 1 && !last.data_crc_ok && last.data.size() >= 3 && last.data[0] == 'K' && is_alpha(last.data[1]) &&
         is_alpha(last.data[2]);
}

// KBI-19: an unusual 19- or 20-sector track.
bool is_kbi19(const Sectors& t) { return t.size() == 19 || t.size() == 20; }

// Opera Soft 32K: 9 sectors, ids 0..8, the last (id 8) a 32K sector (size code 8).
bool is_opera_soft(const Sectors& t) {
  return t.size() == 9 && std::ranges::any_of(t, [](const DecodedSector& s) { return s.r == 8 && s.n == 8; });
}

// Prehistorik: a 4K sector (size code 5) with a "Titus" signature.
bool is_prehistorik(const Sectors& t) {
  return std::ranges::any_of(t, [](const DecodedSector& s) { return s.n == 5 && contains_ascii(s.data, "Titus"); });
}

// Logo Professor: a 10- or 11-sector track whose ids start at 2.
bool is_logo_professor(const Sectors& t) { return (t.size() == 10 || t.size() == 11) && lowest_id(t) == 2; }

// A full 11-sector track, ids from 1: a non-standard tight format.
bool is_eleven_sector(const Sectors& t) { return t.size() == 11 && lowest_id(t) == 1; }

bool is_shadow_of_the_beast(const Sectors& t0, const Sectors& t1) {
  if (t0.size() != 9 || t1.size() != 8) {
    return false;
  }
  for (int i = 0; i < 9; ++i) {
    if (t0[static_cast<std::size_t>(i)].r != 65 + i) {
      return false;
    }
  }
  for (int i = 0; i < 8; ++i) {
    if (t1[static_cast<std::size_t>(i)].r != 17 + i) {
      return false;
    }
  }
  return true;
}

// W.R.M formats ten sectors per track, the extra one id &4A, and runs to track 41; a nine-sector
// copier loses every &4A. Keyed on the banner (on the last formatted track's &4A sector), because
// ten sectors a track is not rare on its own.
bool is_wrm(const FluxDisk& disk) {
  for (int c = 8; c < disk.cylinders(); ++c) {
    const auto t = decode(disk, c);
    if (t.size() < 10) {
      continue;
    }
    for (const auto& s : t) {
      if (s.r == 0x4A && contains_ascii(s.data, "DISC PROTECTION") && contains_ascii(s.data, "W.R.M")) {
        return true;
      }
    }
  }
  return false;
}

// Exopal renumbers tracks 3, 4 and 5 to a consecutive run of nine ids from an arbitrary base (&22,
// &7B, &CF, &D8, &E1 are all attested) instead of the DATA ids &C1-&C9. Not ids 1-9 either: that is
// the +3's (and the PCW's) own format, so every ordinary +3 disk would otherwise be called Exopal.
bool is_exopal(const FluxDisk& disk) {
  if (disk.cylinders() < 6) {
    return false;
  }
  for (int c = 3; c <= 5; ++c) {
    const auto t = decode(disk, c);
    if (t.size() != 9) {
      return false;
    }
    const int lo = lowest_id(t);
    int hi = 0;
    for (const auto& s : t) {
      hi = std::max<int>(hi, s.r);
    }
    if (hi - lo != 8 || lo == 0xC1 || lo == 0x41 || lo == 0x01) {  // nine consecutive, outside DATA, SYSTEM and +3
      return false;
    }
  }
  return true;
}

// The DiscSys engine's impossible track: sixteen sectors whose C, H, R and N all equal the index (N
// up to 15: a nominal 16 MB sector). No copier can reproduce it.
bool is_chrn_ramp(const Sectors& t) {
  if (t.size() != 16) {
    return false;
  }
  for (std::size_t i = 0; i < 16; ++i) {
    const auto& s = t[i];
    if (s.r != i || s.c != i || s.h != i || s.n != i) {
      return false;
    }
  }
  return true;
}

} // namespace

DiskProtection detect_disk_protection(const FluxDisk& disk) {
  using P = DiskProtection;
  const auto t0 = decode(disk, 0);

  // signature strings and distinctive ids first (the most reliable)
  // Speedlock: a nine-sector track 0 carrying its signature. The weak-sector discs have it in the first
  // sector; the 1989 discs (deleted sectors on track 0, an 8K sector on the tracks after: Chase HQ) in
  // their loader's sector, C9 there, which a test of the first sector alone left to read as Long track.
  if (t0.size() == 9) {
    for (const auto& s : t0) {
      if (disk_protection::is_speedlock(9, s.data)) {
        return P::Speedlock;
      }
    }
  }
  for (const auto& s : t0) {
    if (contains_ascii(s.data, "PAUL OWENS")) {
      return P::PaulOwens;
    }
    if (contains_ascii(s.data, "GON DISK PROT")) {
      return P::Hexagon;
    }
  }
  if (is_rainbow_arts(t0)) {
    return P::RainbowArts;
  }
  if (is_kbi(t0)) {
    return P::Kbi;
  }
  if (is_shadow_of_the_beast(t0, decode(disk, 1))) {
    return P::ShadowOfTheBeast;
  }
  if (is_opera_soft(decode(disk, 40)) || is_opera_soft(t0)) {
    return P::OperaSoft;
  }
  if (is_kbi19(t0)) {
    return P::Kbi19;
  }
  if (is_logo_professor(t0)) {
    return P::LogoProfessor;
  }
  if (is_eleven_sector(t0)) {
    return P::ElevenSector;
  }

  // Catalogue-borne signatures. A DATA disk (ids &C1-&C9) has its directory on track 0, a SYSTEM or
  // VENDOR one (&41-&49) on track 2, so the first few tracks cover both.
  for (int c = 0; c < std::min(disk.cylinders(), 4); ++c) {
    for (const auto& s : decode(disk, c)) {
      // DiscLoc hides catalogue entries spelling its own name (DISCLOC / PROTECTION / BY / ODDBALL /
      // SOFTWARE), reserving the blocks they claim so CAT never shows them.
      if (contains_ascii(s.data, "DISCLOC") && contains_ascii(s.data, "PROTECTI")) {
        return P::DiscLoc;
      }
      // Armourloc rewrites the directory so CAT shows an empty disk: "0K free" at offset 2.
      if (ascii_at(s.data, 2, "0K free")) {
        return P::Armourloc;
      }
      if (contains_ascii(s.data, "P.M.S.LOADER") || contains_ascii(s.data, "P.M.S. SPEED DOS")) {
        return P::Pms;
      }
      // ERE Informatique's scheme signs itself on track 0 ("All rigths reserved", misspelt in every
      // image, so the name is the safer half to match).
      if (contains_ascii(s.data, "Remi HERBULOT")) {
        return P::RemiHerbulot;
      }
      if (contains_ascii(s.data, "L.A.T.I.S")) {
        return P::Latis;
      }
      // Micro-Key Systems' DISCLOCK (not Oddball Software's DiscLoc, one letter apart).
      if (contains_ascii(s.data, "MICRO-KEY-SYSTEMS") || contains_ascii(s.data, "DISCLOCK.MKS")) {
        return P::MicroKeySystem;
      }
      // Studio B's whole-disc format for Lord of the Rings, named after its own banner.
      if (contains_ascii(s.data, "Disc format (c) 1986 Studio B")) {
        return P::StudioBDiscFormat;
      }
      // DiscSys signs a version into DISC.BAS as a REM: catches titles whose protection track lies
      // too far in for the structural scan.
      if (contains_ascii(s.data, "discsys v", true)) {
        return P::DiscSys;
      }
    }
  }

  if (is_exopal(disk)) {
    return P::Exopal;
  }
  if (is_wrm(disk)) {
    return P::Wrm;
  }

  // Structural schemes. A DiscSys protection track has been seen anywhere from track 1 to 40.
  const int scan = std::min(disk.cylinders(), 42);
  for (int c = 0; c < scan; ++c) {
    const auto t = decode(disk, c);
    // Rubi signs itself, and is asked about before the long-sector test: its v4 and v5 discs have a
    // declared-8K sector on every track.
    if (any_sector_contains(t, "RUBI V", true) || any_sector_contains(t, "RUBI VOUS", false) ||
        any_sector_contains(t, "RUBI  protection", true) || any_sector_contains(t, "R.B.I", false)) {
      return P::Rubi;
    }
    // Rubi v2: a single track of thirty sectors, most declaring 4K.
    if (t.size() >= 30) {
      return P::Rubi;
    }
    // The CHRN ramp: DiscSys's and Mean Protection System's. Mean signs itself, but not always where
    // a scan can see it; it puts the ramp on track 1, DiscSys from track 15 on.
    if (is_chrn_ramp(t)) {
      if (any_sector_contains(t, "MEAN PROTECTION SYSTEM", true)) {
        return P::MeanProtection;
      }
      return c <= 1 ? P::MeanProtection : P::DiscSys;
    }
    if (is_prehistorik(t)) {
      return P::Prehistorik;
    }
    if (t.size() == 18 && t[0].c >= 0xE0) {
      return P::Alkatraz;
    }
    if (std::ranges::any_of(t, [](const DecodedSector& s) { return s.n >= 6; })) {
      return P::LongTrack;  // a 6K or 8K "long" sector
    }
  }
  return P::None;
}

std::string_view disk_protection_name(DiskProtection p) {
  switch (p) {
  case DiskProtection::None: return "None (or unknown)";
  case DiskProtection::Speedlock: return "Speedlock";
  case DiskProtection::OperaSoft: return "Opera Soft (32K sector)";
  case DiskProtection::LongTrack: return "Long track";
  case DiskProtection::Alkatraz: return "Alkatraz";
  case DiskProtection::PaulOwens: return "Paul Owens";
  case DiskProtection::Hexagon: return "Hexagon";
  case DiskProtection::ShadowOfTheBeast: return "Shadow of the Beast";
  case DiskProtection::RainbowArts: return "Rainbow Arts";
  case DiskProtection::Kbi: return "KBI";
  case DiskProtection::Kbi19: return "KBI-19";
  case DiskProtection::Prehistorik: return "Prehistorik (Titus)";
  case DiskProtection::LogoProfessor: return "Logo Professor";
  case DiskProtection::ElevenSector: return "Eleven sectors";
  case DiskProtection::DiscLoc: return "DiscLoc (Oddball Software)";
  case DiskProtection::Wrm: return "W.R.M";
  case DiskProtection::Exopal: return "Exopal";
  case DiskProtection::Armourloc: return "Armourloc";
  case DiskProtection::MeanProtection: return "Mean Protection System";
  case DiskProtection::DiscSys: return "DiscSys";
  case DiskProtection::Rubi: return "Rubi";
  case DiskProtection::Pms: return "P.M.S.";
  case DiskProtection::RemiHerbulot: return "ERE Informatique (Remi Herbulot)";
  case DiskProtection::Latis: return "L.A.T.I.S";
  case DiskProtection::StudioBDiscFormat: return "Studio B disc format";
  case DiskProtection::MicroKeySystem: return "Micro-Key Systems DISCLOCK";
  }
  return "?";
}

} // namespace vitrine::devices
