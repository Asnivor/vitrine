// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Patrick Mackinlay
// Derived from: MAME @ db241df3f0 src/devices/video/ariel.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Ariel (343S1045), the 256-colour palette and converter of the Macintosh LC and LC II. See README.md.
class Ariel {
public:
  Ariel() { colours_.fill(kOpaque); }
  void reset() { *this = Ariel(); }

  // Registers: the address, the palette (red, green, blue in turn, moving on by itself), the control and the key colour.
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int reg) const;

  [[nodiscard]] std::uint32_t colour(int index) const { return colours_[static_cast<std::size_t>(index)]; }
  [[nodiscard]] std::uint8_t control() const { return control_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kOpaque = 0xff000000;
  enum Register : int { kAddress = 0, kPalette = 1, kControl = 2, kKeyColour = 3 };

  void step();

  std::array<std::uint32_t, 256> colours_{};
  std::uint8_t address_ = 0;
  std::uint8_t part_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t key_colour_ = 0;
};

} // namespace vitrine::devices
