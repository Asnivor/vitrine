// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::gba {

// What a cartridge has beside its ROM, which nothing in its header says outright.
struct Board {
  enum class Save : std::uint8_t { kNone, kSram, kFlash64, kFlash128, kEeprom };

  Save save = Save::kNone;
  bool clock = false;   // Seiko's S-3511A
  bool sun = false;     // Boktai's light sensor
  bool tilt = false;    // Yoshi's and Koro Koro Puzzle's
  bool gyro = false;    // WarioWare: Twisted!'s, and the motor of that and Drill Dozer
  bool mirrors = false; // the ROM is there again behind its end, as the Famicom Mini games check
};

inline constexpr std::size_t kLargestRom = 0x2000000;

// Throws std::runtime_error for what can't be a cartridge.
void check_cartridge(std::span<const std::uint8_t> rom);

// Nintendo's libraries leave their names in the ROM, and with them what they are for; the game's code begins with a
// letter for its sensor.
[[nodiscard]] Board identify_board(std::span<const std::uint8_t> rom);

} // namespace vitrine::cores::gba
