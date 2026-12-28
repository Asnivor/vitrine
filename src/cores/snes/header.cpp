// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/medium/super-famicom.cpp (how a cartridge's kind is found)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/header.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace vitrine::cores::snes {

namespace {

constexpr std::size_t kLoPlace = 0x7FB0;
constexpr std::size_t kHiPlace = 0xFFB0;
constexpr std::size_t kExLoPlace = 0x407FB0;
constexpr std::size_t kExHiPlace = 0x40FFB0;
constexpr std::size_t kHeaderSize = 0x50;

constexpr std::size_t kSubtype = 0x0F;
constexpr std::size_t kTitle = 0x10;
constexpr std::size_t kTitleSize = 21;
constexpr std::size_t kMapMode = 0x25;
constexpr std::size_t kType = 0x26;
constexpr std::size_t kRamSize = 0x28;
constexpr std::size_t kRegion = 0x29;
constexpr std::size_t kMaker = 0x2A;
constexpr std::uint8_t kNewHeader = 0x33; // the codes before the title are there

unsigned word(std::span<const std::uint8_t> rom, std::size_t at) { return rom[at] | rom[at + 1] << 8; }

// How likely a header is there: by the first instruction that the console would run, and by the checksum.
int score(std::span<const std::uint8_t> rom, std::size_t place) {
  constexpr std::array<std::uint8_t, 6> kLikely = {0x78, 0x18, 0x38, 0x9C, 0x4C, 0x5C};
  constexpr std::array<std::uint8_t, 11> kPossible = {0xC2, 0xE2, 0xAD, 0xAE, 0xAC, 0xAF, 0xA9, 0xA2, 0xA0, 0x20, 0x22};
  constexpr std::array<std::uint8_t, 6> kUnlikely = {0x40, 0x60, 0x6B, 0xCD, 0xEC, 0xCC};
  constexpr std::array<std::uint8_t, 5> kNever = {0x00, 0x02, 0xDB, 0x42, 0xFF};
  if (rom.size() < place + kHeaderSize) {
    return 0;
  }
  const unsigned start = word(rom, place + 0x4C);
  if (start < 0x8000) {
    return 0;
  }
  const std::uint8_t opcode = rom[(place & ~std::size_t{0x7FFF}) | (start & 0x7FFF)];
  const auto among = [opcode](const auto& list) { return std::ranges::find(list, opcode) != list.end(); };
  int points =
      (among(kLikely) ? 8 : 0) + (among(kPossible) ? 4 : 0) - (among(kUnlikely) ? 4 : 0) - (among(kNever) ? 8 : 0);
  if (word(rom, place + 0x2C) + word(rom, place + 0x2E) == 0xFFFF) {
    points += 4;
  }
  const unsigned mode = rom[place + kMapMode] & ~0x10U;
  if ((place == kLoPlace && mode == 0x20) || (place == kHiPlace && mode == 0x21)) {
    points += 2;
  }
  return std::max(points, 0);
}

std::string text(std::span<const std::uint8_t> bytes) {
  std::string out;
  for (const std::uint8_t byte : bytes) {
    if (byte >= 0x20 && byte <= 0x7E) {
      out.push_back(static_cast<char>(byte));
    } else if (byte != 0 && byte != 0xFF) {
      out.push_back('?'); // the half-width Japanese letters
    }
  }
  while (!out.empty() && out.back() == ' ') {
    out.pop_back();
  }
  return out;
}

std::string find_serial(std::span<const std::uint8_t> header) {
  constexpr std::size_t kPlace = 2;
  constexpr std::size_t kLetters = 4;
  const auto letters = header.subspan(kPlace, kLetters);
  const bool valid = std::ranges::all_of(
      letters, [](std::uint8_t byte) { return (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z'); });
  return header[kMaker] == kNewHeader && valid ? std::string(letters.begin(), letters.end()) : std::string();
}

Map find_map(std::span<const std::uint8_t> header, std::size_t place, std::string_view title) {
  Map map = place == kLoPlace ? Map::Lo : place == kHiPlace ? Map::Hi : place == kExLoPlace ? Map::ExLo : Map::ExHi;
  // A title that is too long can lie over this byte: then the place decides.
  switch (header[kMapMode] & ~0x10U) {
  case 0x20:
    map = place == kExLoPlace ? Map::ExLo : Map::Lo;
    break;
  case 0x21:
    map = title == "YUYU NO QUIZ DE GO!GO" ? Map::Lo : Map::Hi;
    break;
  case 0x25:
    map = Map::ExHi;
    break;
  default:
    break;
  }
  return map;
}

Chip nec_dsp(std::string_view title) {
  if (title == "DUNGEON MASTER") {
    return Chip::Dsp2;
  }
  if (title.starts_with("SD") && title.ends_with("GX") && title.find('?') != std::string_view::npos) {
    return Chip::Dsp3; // SD Gundam GX, with its name in Japanese
  }
  return title == "PLANETS CHAMP TG3000" || title == "TOP GEAR 3000" ? Chip::Dsp4 : Chip::Dsp1;
}

Chip find_chip(std::span<const std::uint8_t> header, const Header& so_far) {
  const unsigned low = header[kType] & 0x0FU;
  const unsigned high = header[kType] >> 4;
  const std::uint8_t subtype = header[kSubtype];
  if (so_far.serial == "ZBSJ") {
    return Chip::BsX;
  }
  if (so_far.serial == "042J") {
    return Chip::SuperGameBoy;
  }
  constexpr unsigned kSa1 = 3;
  if (low < 3 || (so_far.memory_slot && high != kSa1)) {
    return Chip::None;
  }
  switch (high) {
  case 0x0:
    return nec_dsp(so_far.title);
  case 0x1:
    return Chip::SuperFx;
  case 0x2:
    return Chip::Obc1;
  case kSa1:
    return Chip::Sa1;
  case 0x4:
    return Chip::Sdd1;
  case 0xE:
    return low == 3 ? Chip::SuperGameBoy : Chip::None;
  case 0xF:
    switch (subtype) {
    case 0x00:
      return low == 5 || low == 9 ? Chip::Spc7110 : Chip::None;
    case 0x01:
      return so_far.title == "2DAN MORITA SHOUGI" ? Chip::St011 : Chip::St010;
    case 0x02:
      return Chip::St018;
    case 0x10:
      return Chip::Cx4;
    default:
      return Chip::None;
    }
  default:
    return Chip::None;
  }
}

std::size_t find_ram(std::span<const std::uint8_t> header) {
  constexpr std::size_t kExpansion = 0x0D;
  constexpr std::size_t kSuperFxRam = 0x8000;
  constexpr std::size_t kUnit = 1024;
  std::size_t size = header[kRamSize] == 0 ? 0 : kUnit << (((header[kRamSize] - 1U) & 7U) + 1);
  if (header[kMaker] == kNewHeader && (header[kExpansion] & 7) != 0) {
    size = std::max(size, kUnit << (header[kExpansion] & 7));
  } else if (header[kType] >> 4 == 1) {
    size = std::max(size, kSuperFxRam); // Star Fox doesn't say
    if (text(header.subspan(kTitle, kTitleSize)) == "STAR FOX 2") {
      size = 2 * kSuperFxRam;
    }
  }
  return size;
}

} // namespace

std::span<const std::uint8_t> without_copier(std::span<const std::uint8_t> image) {
  constexpr std::size_t kCopier = 512;
  constexpr std::size_t kPart = 0x8000;
  return image.size() > kPart && image.size() % kPart == kCopier ? image.subspan(kCopier) : image;
}

bool is_sufami(std::span<const std::uint8_t> rom) {
  constexpr std::string_view kMark = "BANDAI SFC-ADX";
  return rom.size() >= kMark.size() && std::ranges::equal(rom.first(kMark.size()), kMark);
}

Header read_header(std::span<const std::uint8_t> rom) {
  constexpr std::array<std::uint8_t, 6> kNtscRegions = {0x00, 0x01, 0x0B, 0x0D, 0x0F, 0x10};
  Header header;
  const int low = score(rom, kLoPlace);
  const int high = score(rom, kHiPlace);
  int far_low = score(rom, kExLoPlace);
  int far_high = score(rom, kExHiPlace);
  far_low += far_low != 0 ? 4 : 0;
  far_high += far_high != 0 ? 4 : 0;
  if (rom.size() < kLoPlace + kHeaderSize) {
    return header;
  }
  header.at = low >= high && low >= far_low && low >= far_high ? kLoPlace
              : high >= far_low && high >= far_high            ? kHiPlace
              : far_low >= far_high                            ? kExLoPlace
                                                               : kExHiPlace;
  const auto bytes = rom.subspan(header.at, kHeaderSize);
  header.found = std::max({low, high, far_low, far_high}) > 0;
  header.title = text(bytes.subspan(kTitle, kTitleSize));
  header.serial = find_serial(bytes);
  header.memory_slot = header.serial.size() == 4 && header.serial.front() == 'Z' && header.serial.back() == 'J' &&
                       header.serial != "ZBSJ";
  header.map = find_map(bytes, header.at, header.title);
  header.chip = find_chip(bytes, header);
  if (is_sufami(rom)) {
    header.chip = Chip::SufamiTurbo;
  }
  const unsigned type = bytes[kType];
  if (type >> 4 == 5) {
    header.clock = Clock::Sharp;
  } else if (header.chip == Chip::Spc7110 && (type & 0x0F) == 9) {
    header.clock = Clock::Epson;
  }
  header.ram = find_ram(bytes);
  const unsigned parts = type & 0x0F;
  // The first F-Zero has a battery that its header doesn't tell of.
  header.battery = type == 1 || parts == 2 || parts == 5 || parts == 6 || header.clock != Clock::None;
  header.pal = std::ranges::find(kNtscRegions, bytes[kRegion]) == kNtscRegions.end();
  return header;
}

std::size_t chip_rom_size(std::span<const std::uint8_t> rom, const Header& header) {
  struct Kind {
    std::size_t part;
    std::size_t rest;
  };
  Kind kind{};
  switch (header.chip) {
  case Chip::Dsp1:
  case Chip::Dsp2:
  case Chip::Dsp3:
  case Chip::Dsp4:
    kind = {0x8000, 0x2000};
    break;
  case Chip::St010:
  case Chip::St011:
    kind = {0x10000, 0xD000};
    break;
  case Chip::St018:
    kind = {0x40000, 0x28000};
    break;
  case Chip::Cx4:
    kind = {0x8000, 0xC00};
    break;
  case Chip::SuperGameBoy:
    kind = {0x8000, 0x100};
    break;
  default:
    return 0;
  }
  return rom.size() % kind.part == kind.rest ? kind.rest : 0;
}

const char* chip_name(Chip chip) {
  constexpr std::array<const char*, 17> kNames = {"none",    "DSP-1", "DSP-2",          "DSP-3", "DSP-4",       "ST010",
                                                  "ST011",   "ST018", "Super FX",       "OBC1",  "SA-1",        "S-DD1",
                                                  "SPC7110", "Cx4",   "Super Game Boy", "BS-X",  "Sufami Turbo"};
  return kNames[static_cast<std::size_t>(chip)];
}

} // namespace vitrine::cores::snes
