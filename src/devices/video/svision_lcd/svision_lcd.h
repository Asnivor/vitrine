// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Watara Supervision's liquid crystal panel and the part of its chip that feeds it: 160 by 160 dots in four
// greys, two bits a dot, from 8K of video RAM of 48 bytes (192 dots) a line.
//
// The panel is scanned on a clock of its own, which has nothing to do with the machine's NMI. A line takes
// (XSIZE & FCh) + 4 dots at six clocks for every four, 246 clocks as every game sets it, and a field YSIZE lines:
// 39,360 clocks, 101.6 fields a second. A program can't read where the scan is, but every write of the system
// control register sends it back to the top left. The glass keeps what it was last given, so a width under 160
// leaves the columns to the right as they were.
//
// The chip sends one bit of each dot in one field and the other bit in the next, and the glass is slow enough to
// average them. Here every field draws whole dots, so the picture has its four greys without the flicker, and the
// glass's slowness isn't simulated.
//
// Written from Kevin Horton's measurements ("Supervision Reverse Engineering Notes", V4.00, 2011). The greys are
// MAME's (svision.cpp, Peter Trauner).
class SvisionLcd {
public:
  static constexpr int kWidth = 160;
  static constexpr int kHeight = 160;
  static constexpr int kLineBytes = 48;
  static constexpr int kVideoRamSize = 0x2000;
  static constexpr int kWrapAt = 0x1FE0; // the 170th line's address, which the chip takes for 0

  static constexpr std::array<std::uint32_t, 4> kGreys = {0xFFE0E0E0u, 0xFFB9B9B9u, 0xFF545454u, 0xFF121212u};

  enum Register { XSize, YSize, XScroll, YScroll };

  void reset();
  void write_register(int reg, std::uint8_t value) { registers_[static_cast<std::size_t>(reg & 3)] = value; }
  void set_display_on(bool on);
  // A write of the system control register: the scan starts again at the top left.
  void restart();

  // One clock of the machine.
  void tick(std::span<const std::uint8_t, kVideoRamSize> video_ram) {
    if (--clocks_left_ <= 0) {
      end_line(video_ram);
    }
  }

  // The glass as it stands.
  void render(std::span<std::uint32_t> out) const;

  void sync_state(emu::StateArchive& archive);

private:
  void end_line(std::span<const std::uint8_t, kVideoRamSize> video_ram);
  void start_field();
  [[nodiscard]] int line_clocks() const { return ((registers_[XSize] & 0xFC) + 4) / 4 * 6; }

  std::array<std::uint8_t, 4> registers_{};
  bool display_on_ = false;
  int line_ = 0;
  int line_address_ = 0;
  int clocks_left_ = 6;
  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kHeight> glass_{};
};

} // namespace vitrine::devices
