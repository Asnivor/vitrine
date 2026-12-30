// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, Copyright (c) 2004-2025 ares team, Near et al

#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices::optical {

// The disc's picture as the player gives it out just now, and how it is mixed with that of the console.
struct LaserPicture {
  bool mixed = false;                 // else the console's own is all there is
  std::span<const std::uint8_t> dots; // red, green and blue, of 525 lines; empty: black
  int width = 0;                      // 0: there is no LaserDisc
  bool woven = false;                 // both fields, one after the other
  bool even = false;                  // or the second alone
  // How much of the console's covers it, of 63, for each of four kinds of the console's dots. Sega's module knows what
  // is drawn and the backdrop; NEC's knows sprites, background, backdrop and what is outside the picture.
  std::array<std::uint8_t, 4> covers{63, 63, 63, 63};
};

// Where a row of a console's dots lies on the disc's picture.
struct LaserRow {
  int line = 0;           // of 525, from the first blanked one: the second field's begin at 263
  std::int32_t first = 0; // the first dot's left edge on the disc's line, whose dots are 65536 wide
  std::int32_t dot = 0;   // and a dot's width there: at most that of one of the disc's
};

// Puts the disc's picture behind a row of a console's dots. The byte above the colour is FFh for the first kind, FEh for
// the second, and so on.
void put_laser_behind(const LaserPicture& picture, const LaserRow& where, std::span<std::uint32_t> row);

} // namespace vitrine::devices::optical
