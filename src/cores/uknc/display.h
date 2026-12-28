// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468
//               emulator/Emulator.cpp (Emulator_PrepareScreenRGB32) and ScreenView.cpp (the colours)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::uknc {

// The picture: a list in plane 0 that gives every line its address in the three planes, and before it, where a line
// asks for it, a palette or the scale, the shades and the cursor.
class Display {
public:
  static constexpr int kWidth = 640;
  static constexpr int kLines = 307;     // in the list
  static constexpr int kFirstShown = 19; // the ones before are in the vertical blanking
  static constexpr int kShown = kLines - kFirstShown;

  // A new frame: the list starts again.
  void start_frame();

  // Reads the next line's entry and draws it, if `out` is not null. `plane0` has 64K; `planes12` has planes 1 and 2 in
  // turn, byte by byte.
  void line(std::span<const std::uint8_t> plane0, std::span<const std::uint8_t> planes12, bool colour,
            std::uint32_t* out);

  // A colour: Y, R, G and B in the low four bits, and three above them that dim red, green and blue.
  [[nodiscard]] static std::uint32_t rgb(int code);
  // What a monochrome monitor makes of a colour.
  [[nodiscard]] static std::uint32_t grey(std::uint32_t colour);

  void sync_state(emu::StateArchive& archive);

private:
  std::uint16_t entry_ = 0;  // the next line's address in the list
  bool long_entry_ = false;  // it has two words more, in front
  bool has_palette_ = false; // and they are a palette
  std::uint8_t scale_ = 0;   // a dot is 1, 2, 4 or 8 wide
  std::uint8_t dimmed_ = 0;
  std::uint32_t palette_ = 0;
  bool cursor_on_ = false;
  bool thin_cursor_ = false; // one dot, not a whole byte's
  std::uint8_t cursor_colour_ = 0;
  std::uint8_t cursor_byte_ = 0;
  std::uint8_t cursor_dot_ = 0;
};

} // namespace vitrine::cores::uknc
