// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nes/image.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine::cores::nes {
namespace {

constexpr std::array<std::uint8_t, 4> kMark = {'N', 'E', 'S', 0x1A};
constexpr std::size_t kHeader = 16;
constexpr std::size_t kTrainer = 512;
constexpr std::size_t kPrgUnit = 0x4000;
constexpr std::size_t kChrUnit = 0x2000;
constexpr std::size_t kMost = 0x4000000;

// NES 2.0: twelve bits of units, or with the upper four set a power of two times 1, 3, 5 or 7.
std::size_t rom_size(unsigned low, unsigned high, std::size_t unit) {
  constexpr unsigned kExponent = 15;
  if (high != kExponent) {
    return (static_cast<std::size_t>(high) << 8 | low) * unit;
  }
  const unsigned power = low >> 2;
  constexpr unsigned kMostPower = 26;
  return power > kMostPower ? kMost + 1 : (std::size_t{1} << power) * ((low & 3U) * 2 + 1);
}
std::size_t ram_size(unsigned shift) { return shift == 0 ? 0 : std::size_t{64} << shift; }

std::vector<std::uint8_t> part(std::span<const std::uint8_t> bytes, std::size_t& at, std::size_t size,
                               std::size_t least) {
  if (at + std::min(size, least) > bytes.size()) {
    throw std::runtime_error("this file is shorter than its header says");
  }
  // One that lacks its end is taken with what is missing left blank
  const auto there = bytes.subspan(at, std::min(size, bytes.size() - at));
  std::vector<std::uint8_t> all(there.begin(), there.end());
  all.resize(size, 0xFF);
  at += size;
  return all;
}

// What an old header doesn't tell: the RAM for the picture that a board has instead of a ROM.
std::size_t usual_chr_ram(int mapper) {
  constexpr std::size_t kK = 0x400;
  switch (mapper) {
  case 13:
    return 16 * kK;
  case 28:
  case 30:
  case 96:
  case 111:
    return 32 * kK;
  default:
    return 8 * kK;
  }
}

} // namespace

bool is_image(std::span<const std::uint8_t> bytes) {
  return bytes.size() > kHeader && std::equal(kMark.begin(), kMark.end(), bytes.begin());
}

Game read_image(std::span<const std::uint8_t> bytes) {
  if (!is_image(bytes)) {
    throw std::runtime_error("this isn't an iNES file");
  }
  Game game;
  const auto header = bytes.first(kHeader);
  const unsigned flags = header[6];
  unsigned more = header[7];
  game.detailed = (more & 0x0C) == 0x08;
  if (!game.detailed && std::ranges::any_of(header.subspan(12), [](std::uint8_t byte) { return byte != 0; })) {
    more = 0; // old tools wrote their names here
  }
  game.mapper = static_cast<int>(flags >> 4 | (more & 0xF0));
  game.vertical = (flags & 1) != 0;
  game.battery = (flags & 2) != 0;
  game.four_pages = (flags & 8) != 0;
  if ((more & 3) == 1) {
    throw std::runtime_error("this is a game of Nintendo's Vs. System, an arcade machine");
  }

  std::size_t prg_size = header[4] * kPrgUnit;
  std::size_t chr_size = header[5] * kChrUnit;
  if (game.detailed) {
    game.mapper |= (header[8] & 15) << 8;
    game.submapper = header[8] >> 4;
    prg_size = rom_size(header[4], header[9] & 15U, kPrgUnit);
    chr_size = rom_size(header[5], header[9] >> 4, kChrUnit);
    game.ram = ram_size(header[10] & 15U);
    game.kept_ram = ram_size(header[10] >> 4);
    game.chr_ram = ram_size(header[11] & 15U) + ram_size(header[11] >> 4);
    constexpr std::array<Region, 4> kRegions = {Region::Ntsc, Region::Pal, Region::Any, Region::Dendy};
    game.region = kRegions[header[12] & 3];
    game.expansion = header[15] & 0x3F;
  } else {
    if (header[4] == 0) {
      constexpr std::size_t kUnits = 256;
      prg_size = kUnits * kPrgUnit;
    }
    constexpr std::size_t kUsual = 0x2000;
    (game.battery ? game.kept_ram : game.ram) = kUsual;
    game.chr_ram = chr_size == 0 ? usual_chr_ram(game.mapper) : 0;
    if ((more & 0xFC) != 0 || header[9] < 2) {
      game.region = (header[9] & 1) != 0 ? Region::Pal : Region::Any;
    }
  }
  if (prg_size == 0 || prg_size > kMost || chr_size > kMost) {
    throw std::runtime_error("this file's header can't be right");
  }
  std::size_t at = kHeader;
  if ((flags & 4) != 0) {
    game.trainer = part(bytes, at, kTrainer, kTrainer);
  }
  game.prg = part(bytes, at, prg_size, std::min(prg_size, kPrgUnit));
  if (chr_size != 0) {
    game.chr = part(bytes, at, chr_size, 1);
  }
  // Files from before the Datach had a number of its own. No other game on that board is as large and has no CHR ROM.
  constexpr std::size_t kDatachSize = 0x40000;
  if (game.mapper == 16 && game.prg.size() == kDatachSize && game.chr.empty()) {
    game.mapper = 157;
    game.submapper = 0;
    game.chr_ram = std::max<std::size_t>(game.chr_ram, 0x2000);
  }
  return game;
}

} // namespace vitrine::cores::nes
