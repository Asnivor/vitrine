// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The video part of the Gamate's chip (Bit Corporation, 1990): a 160 by 150 dot liquid crystal display in four tones,
// from two planes of 8K, each a bitmap of 256 by 256 dots with 32 bytes to a row. The processor reaches the planes only
// through a port with an address that steps by itself.
//
// The picture scrolls over all 256 columns and over the first 200 rows. The rows below those are for the two ways of
// keeping some lines at the top still: a bit in the control register that puts rows D0h to DFh there, and Y scroll
// values from C8h, which nothing is known to use.
//
// The chip sends each line three times, the second plane twice, and the glass averages them to four tones.
//
// Written from Kevin Horton's measurements ("Gamate Inside", V1.00, 2016). The tones' colours are MAME's
// (gamate_v.cpp, David Haywood), which are by eye from films of the machine.
class GamateVideo {
public:
  enum Register : int { Control = 1, XScroll = 2, YScroll = 3, AddressLow = 4, AddressHigh = 5, Read = 6, Write = 7 };

  static constexpr int kWidth = 160;
  static constexpr int kHeight = 150;
  static constexpr int kLineClocks = 486; // of the machine's 4.433 MHz: three times 162
  static constexpr int kFrameClocks = kLineClocks * kHeight;
  static constexpr std::size_t kPlaneSize = 0x2000;

  static constexpr std::array<std::uint32_t, 4> kTones = {0xFF6BA64Au, 0xFF437A63u, 0xFF255955u, 0xFF12424Cu};

  void power_on();
  void reset(); // the video RAM keeps what it holds

  // The port at 5006h: the byte at the address, which steps on.
  [[nodiscard]] std::uint8_t read_data();
  void write_register(int reg, std::uint8_t value);

  // One line of the glass from the registers as they stand. With the display stopped, `out` keeps what it has.
  void draw_line(int line, std::span<std::uint32_t> out) const;

  // The first plane, then the second.
  [[nodiscard]] std::span<std::uint8_t> vram() { return vram_; }

  void sync_state(emu::StateArchive& archive);

private:
  void step();
  [[nodiscard]] std::uint8_t& byte_at_address() {
    return vram_[(second_plane_ ? kPlaneSize : 0) + static_cast<std::size_t>(address_)];
  }

  std::array<std::uint8_t, 2 * kPlaneSize> vram_{};
  std::uint8_t control_ = 0;
  std::uint8_t scroll_x_ = 0;
  std::uint8_t scroll_y_ = 0;
  bool second_plane_ = false;
  int address_ = 0; // thirteen bits
};

} // namespace vitrine::devices
