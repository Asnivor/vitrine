// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0 src/mame/rm/rmnimbus_v.cpp (what the registers and their modes do)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::nimbus {

// The Nimbus's video gate array and its 64K, which the CPU can't see: it moves an X and a Y counter with writes to
// ports 00h to 1Eh, and the array turns each word written into one to sixteen pixels there. Four bits make a pixel of
// the 320-pixel screen; each half of them is a pixel of the 640-pixel one.
//
// The raster is 312 lines of 512 CPU clocks: the BIOS sets its clock's timer to 159,744 of them, and starts it with the
// frame's blanking.
class Video {
public:
  static constexpr int kLineClocks = 512;
  static constexpr int kLines = 312;
  static constexpr int kFrameClocks = kLineClocks * kLines;
  static constexpr int kWidth = 832; // 52 us of 16 MHz dots
  static constexpr int kHeight = 288;

  Video();

  void reset();
  // Ports 00h to 30h, whole words. `clock` counts from the start of a frame.
  [[nodiscard]] std::uint16_t read(int port, std::int64_t clock);
  void write(int port, std::uint16_t value);

  // Draws the lines that have begun by then.
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const { return next_line_; }

  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }
  // For a debugger: two bits of every byte are used.
  [[nodiscard]] std::vector<std::uint8_t>& memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The memory as pixels of the 640-pixel screen, two bits each.
  static constexpr int kStride = 1024;
  static constexpr int kRows = 256;

  [[nodiscard]] bool fine() const { return (mode_ & 0x10) != 0; } // 640 pixels or 800
  [[nodiscard]] std::uint8_t& at(int x, int y) {
    return memory_[static_cast<std::size_t>(y & (kRows - 1)) * kStride + static_cast<std::size_t>(x & (kStride - 1))];
  }
  void put(int x, int y, int value);
  void put_coarse(int x, int y, int value);
  void put_line(int x, int y, unsigned data, int pixels, int bits);
  [[nodiscard]] unsigned get_line(int x, int y, int pixels, int bits);
  [[nodiscard]] std::uint16_t read_pixels();
  void update(std::uint16_t data);
  [[nodiscard]] std::uint16_t status(std::int64_t clock) const;
  void draw_line(int line);

  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, 16> colours_{};
  std::array<std::uint16_t, 4> palette_{};
  std::uint16_t x_ = 0;
  std::uint16_t y_ = 0;
  std::uint8_t scroll_ = 0;
  std::uint8_t update_mode_ = 0;
  std::uint8_t pens_ = 0;
  std::uint8_t mode_ = 0;
  std::int64_t next_line_ = 0;
};

} // namespace vitrine::cores::nimbus
