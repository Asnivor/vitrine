// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/medium/super-famicom.cpp (how a cartridge's kind is found)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::snes {

// How the ROM lies in the console's space.
enum class Map : std::uint8_t { Lo, Hi, ExLo, ExHi };

// What a cartridge has besides its ROM and RAM.
enum class Chip : std::uint8_t {
  None,
  Dsp1, // NEC uPD7725
  Dsp2,
  Dsp3,
  Dsp4,
  St010, // NEC uPD96050
  St011,
  St018, // ARM
  SuperFx,
  Obc1,
  Sa1,
  Sdd1,
  Spc7110,
  Cx4,
  SuperGameBoy,
  BsX,         // the Satellaview's base cartridge
  SufamiTurbo, // Bandai's
  SuperGameBoy2,
};
enum class Clock : std::uint8_t { None, Sharp, Epson };

struct Header {
  bool found = false;
  std::size_t at = 0; // the maker's and game's codes; the title is at 10h
  Map map = Map::Lo;
  Chip chip = Chip::None;
  Clock clock = Clock::None;
  bool pal = false;
  bool battery = false;
  bool memory_slot = false; // for a Satellaview memory pack
  std::size_t ram = 0;
  std::string title;
  std::string serial; // four letters, or none
};

// Without the 512 bytes that some copiers put in front.
[[nodiscard]] std::span<const std::uint8_t> without_copier(std::span<const std::uint8_t> image);
// A small cartridge for the Sufami Turbo, or its base.
[[nodiscard]] bool is_sufami(std::span<const std::uint8_t> rom);
[[nodiscard]] Header read_header(std::span<const std::uint8_t> rom);
// Some images have the ROM of the cartridge's chip at their end: its size, or 0.
[[nodiscard]] std::size_t chip_rom_size(std::span<const std::uint8_t> rom, const Header& header);

[[nodiscard]] const char* chip_name(Chip chip);

} // namespace vitrine::cores::snes
