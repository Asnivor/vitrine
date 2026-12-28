// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 猫大名ねこ猫
// Derived from: PD777 @ 27a1daa839 source/core/romSetup.cpp and KeyStatus.h (each cartridge's wires, the slanted
// characters)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written as a table, with the buttons that
// each game uses as directions.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::cassvisn {

// The console's keys lie in five rows of seven. A cartridge's own wires decide which of the chip's strobes asks for a
// row and which of its inputs a column comes to.
//
//          K1     K2     K3     K4      K5   K6      K7
//   Main   Start  left   right  Select  Aux            the first player's lever
//   Second        left   right                         the second's
//   Upper                                    Push 4  Push 3
//   Lower                                    Push 2  Push 1
//   Course the switch's five positions
enum class Row : std::uint8_t { Main, Second, Upper, Lower, Course };
inline constexpr std::size_t kRows = 5;
inline constexpr std::size_t kColumns = 7;

// The push buttons that a game with ladders or a maze takes for a lever's directions, as a number each: bit 0 is
// Push 1.
struct Directions {
  std::uint8_t left = 0;
  std::uint8_t right = 0;
  std::uint8_t up = 0;
  std::uint8_t down = 0;
};

inline constexpr std::array<std::uint8_t, kColumns> kStraight{0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40};

struct Game {
  std::string_view patterns;                              // the SHA-1 of the chip's characters; empty: any other
  std::array<std::uint8_t, kRows> strobes{1, 1, 2, 2, 0}; // D1 to D4 by number; 0: not connected
  std::array<std::uint8_t, kColumns> inputs = kStraight;  // for K1 to K7 of a row
  std::span<const std::uint8_t> slanted{};                // the first of each seven such characters
  Directions directions{};
};

// The game whose characters these are, or the usual wires.
[[nodiscard]] const Game& find_game(std::span<const std::uint8_t> patterns);

} // namespace vitrine::cores::cassvisn
