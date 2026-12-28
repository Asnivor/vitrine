// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause AND MIT
// copyright-holders:Wilbert Pol
// Copyright (c) 2015-2020 Lior Halphon
// Derived from: MAME @ db241df3f0 src/mame/nintendo/gb.cpp (the Mega Duck's registers)
//               SameDuck @ 040e19c379 Core/gb.h (the same, where the two differ)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/soc/game_boy/registers.h"

#include <array>
#include <cstddef>
#include <cstdint>

// The chip of the Mega Duck is a Game Boy's with its registers in another order and the bits of some of them too.
namespace vitrine::devices::gb {

inline constexpr std::uint8_t kNowhere = 0x7F; // a place without a register

// Where the Game Boy has the register that the Mega Duck has here; both from FF00h.
constexpr std::uint8_t nintendo_index(std::uint8_t index) {
  constexpr std::array<std::uint8_t, 16> kPicture = {kLcdc, kStat, kScy, kScx, kObp0,    kObp1,    kWy,      kWx,
                                                     kLy,   kLyc,  kDma, kBgp, kNowhere, kNowhere, kNowhere, kNowhere};
  constexpr std::array<std::uint8_t, 16> kSound = {kNr10, kNr12, kNr11, kNr13, kNr14, kNr21, kNowhere, kNr22,
                                                   kNr23, kNr24, kNr30, kNr31, kNr32, kNr34, kNr33,    kNowhere};
  constexpr std::array<std::uint8_t, 7> kMoreSound = {kNr41, kNr43, kNr42, kNr44, kNr50, kNr52, kNr51};
  constexpr std::uint8_t kSoundAt = 0x20;
  constexpr std::uint8_t kMoreSoundAt = 0x40;
  if (index < kNr10 || (index >= kWaveRam && index <= kWaveRamEnd)) {
    return index;
  }
  if (index < kSoundAt) {
    return kPicture[index % kPicture.size()];
  }
  if (index < kWaveRam) {
    return kSound[index % kSound.size()];
  }
  const std::size_t more = index - std::size_t{kMoreSoundAt};
  return more < kMoreSound.size() ? kMoreSound[more] : kNowhere;
}

// The bits of LCDC, from the lowest: the Game Boy's place of each of the Mega Duck's.
inline constexpr std::array<std::uint8_t, 8> kLcdcBits = {1, 2, 3, 6, 4, 5, 0, 7};

constexpr std::uint8_t swap_nibbles(std::uint8_t value) { return low8(unsigned{value} << 4 | value >> 4U); }
// The third voice's level: from a quarter up to all of it, where the Game Boy counts down.
constexpr std::uint8_t turn_level(std::uint8_t value) {
  constexpr unsigned kLevel = 0x60;
  constexpr unsigned kStep = 0x20;
  return low8((value & ~kLevel) | ((~unsigned{value} + kStep) & kLevel));
}

// A byte for the Game Boy's register `index`, from the Mega Duck's program and back to it.
constexpr std::uint8_t to_nintendo(std::uint8_t index, std::uint8_t value) {
  switch (index) {
  case kLcdc: {
    unsigned out = 0;
    for (std::size_t bit = 0; bit < kLcdcBits.size(); ++bit) {
      out |= (unsigned{value} >> bit & 1U) << kLcdcBits[bit];
    }
    return low8(out);
  }
  case kNr12:
  case kNr22:
  case kNr42:
  case kNr43:
    return swap_nibbles(value);
  case kNr32:
    return turn_level(value);
  default:
    return value;
  }
}
constexpr std::uint8_t from_nintendo(std::uint8_t index, std::uint8_t value) {
  if (index != kLcdc) {
    return to_nintendo(index, value);
  }
  unsigned out = 0;
  for (std::size_t bit = 0; bit < kLcdcBits.size(); ++bit) {
    out |= (unsigned{value} >> kLcdcBits[bit] & 1U) << bit;
  }
  return low8(out);
}

} // namespace vitrine::devices::gb
