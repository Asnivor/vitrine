// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::tiki100 {

// The Tiki 100's picture: 32K of memory read out through a shift register at 20 MHz, 1024 dots by 256 lines. Every line
// is 80 groups of 16 dots, 64 of them shown. The lowest four bits of the shift register are latched every one, two or
// four dots, and look a colour up in a palette of sixteen, each of 256; a mode of two colours is one whose palette says
// the same for the bits it doesn't use. Time is the CPU's 4 MHz clock from the start of the frame.
//
// Written from the technical handbook (Kontiki Data, 1984, chapter 4) and MAME's description of the shift register
// (src/mame/tiki/tiki100.cpp, BSD-3-Clause, Curt Coder and Frode van der Meeren).
class Video {
public:
  static constexpr int kLineCycles = 256;
  static constexpr int kLines = 312;
  static constexpr int kFrameCycles = kLineCycles * kLines;
  static constexpr std::size_t kMemorySize = 0x8000;

  Video();

  void power_on();

  // The registers. Each draws the picture up to now first.
  void set_mode(int now, std::uint8_t value); // port &0C: the palette's entry, the resolution, whether to write it
  void set_colour(std::uint8_t value) { colour_ = value; } // port &14
  void set_scroll(int now, std::uint8_t value);            // the sound chip's port: added to the line's number

  // The CPU's window on the memory moves with the scroll.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return memory_[place(address)]; }
  void write(int now, std::uint16_t address, std::uint8_t value) {
    run_until(now);
    memory_[place(address)] = value;
  }
  [[nodiscard]] std::span<std::uint8_t, kMemorySize> memory() { return memory_; }
  // The cycles that an access has to wait: the CPU has every other half of a group of 16 dots.
  [[nodiscard]] static int wait_cycles(int now);

  void run_until(int now);
  void end_frame();
  void set_render(bool on) { render_ = on; }

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kGroupsPerLine = 80;
  static constexpr int kGroupsShown = 64;
  static constexpr int kGroupDots = 16;
  static constexpr int kWidth = kGroupsShown * kGroupDots;
  static constexpr int kHeight = 256;
  static constexpr std::size_t kColours = 16;

  [[nodiscard]] std::size_t place(std::uint16_t address) const {
    return (address + (std::size_t{scroll_} << 7)) & (kMemorySize - 1);
  }
  void draw_group(int line, int column);

  std::array<std::uint8_t, kMemorySize> memory_{};
  std::array<std::uint8_t, kColours> palette_{}; // as written, inverted
  std::array<std::uint32_t, kColours> pixels_of_{};
  std::uint8_t mode_ = 0;
  std::uint8_t colour_ = 0;
  std::uint8_t scroll_ = 0;
  std::uint8_t latch_ = 0; // the pixel on its way to the palette
  int group_ = 0;          // of the frame, the next to draw
  bool render_ = true;
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::tiki100
