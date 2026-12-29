// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/gba/cartridge.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string_view>

namespace vitrine::cores::gba {
namespace {

constexpr std::size_t kHeader = 0xC0;
constexpr std::size_t kGameCode = 0xAC;

struct Library {
  std::string_view name;
  Board::Save save;
};
constexpr std::array<Library, 6> kLibraries = {{{"EEPROM_V", Board::Save::kEeprom},
                                                {"SRAM_V", Board::Save::kSram},
                                                {"SRAM_F_V", Board::Save::kSram},
                                                {"FLASH_V", Board::Save::kFlash64},
                                                {"FLASH512_V", Board::Save::kFlash64},
                                                {"FLASH1M_V", Board::Save::kFlash128}}};
constexpr std::string_view kClockLibrary = "SIIRTC_V";

} // namespace

void check_cartridge(std::span<const std::uint8_t> rom) {
  if (!rom.empty() && rom.size() < kHeader) {
    throw std::runtime_error("This is too short for a Game Boy Advance cartridge.");
  }
  if (rom.size() > kLargestRom) {
    throw std::runtime_error("This is too long for a Game Boy Advance cartridge, which has 32 MB at most.");
  }
}

Board identify_board(std::span<const std::uint8_t> rom) {
  Board board;
  if (rom.size() < kHeader) {
    return board;
  }
  const auto stands = [&](std::size_t at, std::string_view name) {
    return at + name.size() <= rom.size() &&
           std::ranges::equal(rom.subspan(at, name.size()), name, {}, {}, [](char c) { return std::uint8_t(c); });
  };
  for (std::size_t at = 0; at < rom.size(); at += 4) { // the compiler puts them at whole words
    const std::uint8_t first = rom[at];
    if (first == 'S' && stands(at, kClockLibrary)) {
      board.clock = true;
    }
    if (board.save == Board::Save::kNone && (first == 'E' || first == 'S' || first == 'F')) {
      const auto library = std::ranges::find_if(kLibraries, [&](const Library& each) { return stands(at, each.name); });
      if (library != kLibraries.end()) {
        board.save = library->save;
      }
    }
  }
  switch (rom[kGameCode]) {
  case 'F':
    board.mirrors = true;
    break;
  case 'K':
    board.tilt = true;
    break;
  case 'R':
  case 'V':
    board.gyro = true;
    break;
  case 'U':
    board.sun = true;
    board.clock = true;
    break;
  default:
    break;
  }
  return board;
}

} // namespace vitrine::cores::gba
