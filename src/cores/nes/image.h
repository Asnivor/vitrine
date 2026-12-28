// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::nes {

enum class Region : std::uint8_t { Ntsc, Pal, Any, Dendy };

// A cartridge as its file describes it.
struct Game {
  int mapper = 0; // which board, by the numbers that iNES began
  int submapper = 0;
  std::vector<std::uint8_t> prg; // the program's ROM, and the picture's
  std::vector<std::uint8_t> chr;
  std::size_t ram = 0; // the RAMs in bytes, those on a battery counted apart
  std::size_t kept_ram = 0;
  std::size_t chr_ram = 0;
  bool battery = false;
  bool vertical = false; // how the pages of names are soldered: side by side
  bool four_pages = false;
  bool detailed = false; // an NES 2.0 file, which tells the RAMs and the region
  Region region = Region::Any;
  std::uint8_t expansion = 0;        // what NES 2.0 says is plugged in
  std::vector<std::uint8_t> trainer; // 512 bytes for 7000h
};

[[nodiscard]] bool is_image(std::span<const std::uint8_t> bytes);
// An iNES or NES 2.0 file. Throws std::runtime_error for one that is broken, or of an arcade machine.
[[nodiscard]] Game read_image(std::span<const std::uint8_t> bytes);

} // namespace vitrine::cores::nes
