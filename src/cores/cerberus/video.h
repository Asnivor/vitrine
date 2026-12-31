// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cerberus {

// FAT-SCUNK and FAT-CAVIA, the picture of the CERBERUS 2100: a VGA 640x480 frame of 40x30 characters of 8x8 dots,
// each dot drawn as 2x2 pixels, the token in video memory choosing the foreground colour (FATSCUNK.PLD, the
// multi-colour version of 28 January 2024). The screen is redrawn as the counters scan it, so a character or a
// bitmap changed between two lines shows on the lines below. Time is the 25.175 MHz pixel clock: one tick() is one
// pixel, and 800 x 525 ticks make a frame.
class Video {
public:
  static constexpr int kPixelClock = 25'175'000;
  static constexpr int kLinePixels = 800;
  static constexpr int kActivePixels = 640;
  static constexpr int kLines = 525;
  static constexpr int kActiveLines = 480;
  static constexpr int kFrameTicks = kLinePixels * kLines;
  static constexpr int kColumns = 40;
  static constexpr int kRows = 30;
  static constexpr int kCellPixels = kActivePixels / kColumns; // 16: eight dots of two pixels
  static constexpr int kCellLines = kActiveLines / kRows;       // 16: eight rows of two lines
  static constexpr std::uint16_t kCharacterMemory = 0xF000;
  static constexpr std::uint16_t kVideoMemory = 0xF800;

  explicit Video(std::uint8_t* memory);

  // One pixel clock.
  void tick() {
    if ((h_ % kCellPixels) == 0 && h_ < kActivePixels && v_ < kActiveLines) {
      latch_cell();
    }
    if (++h_ == kLinePixels) {
      h_ = 0;
      v_ = v_ + 1 == kLines ? 0 : v_ + 1;
    }
  }
  // The pixel clocks in which nothing is latched and no line ends, and the passing of so many.
  [[nodiscard]] int quiet() const {
    const int line_end = kLinePixels - 1 - h_;
    if (h_ >= kActivePixels || v_ >= kActiveLines) {
      return line_end;
    }
    return std::min((kCellPixels - h_ % kCellPixels) % kCellPixels, line_end);
  }
  void pass(int clocks) { h_ += clocks; }
  // At the start of a frame the counters are where the hardware's reset put them.
  void restart_frame();

  // Whether the video port is reading `address` right now (active display only): what makes a dual-ported
  // memory answer a write with !BUSY (FATSPACER's PAUSE terms).
  [[nodiscard]] bool reading(std::uint16_t address) const;
  // Pixel clocks left in the character cell being scanned now.
  [[nodiscard]] int cell_remaining() const { return kCellPixels - (h_ % kCellPixels); }
  [[nodiscard]] bool in_frame() const { return v_ < kActiveLines && h_ < kActivePixels; }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int width() const { return kActivePixels; }
  [[nodiscard]] int height() const { return kActiveLines; }

  // The foreground colour of a token, from FATSCUNK's RED, GREEN and BLUE equations.
  [[nodiscard]] static std::uint32_t colour_of(std::uint8_t token);

  void sync_state(emu::StateArchive& archive);

private:
  void latch_cell();

  std::uint8_t* memory_;
  std::vector<std::uint32_t> pixels_;
  int h_ = 0;
  int v_ = 0;
  std::uint8_t token_ = 0;  // CA7..0: the token of the cell being scanned
  std::uint8_t row_ = 0;    // which glyph row (0..7) of the cell's 16 lines
  std::uint8_t glyph_ = 0;  // the character byte being shifted out
};

} // namespace vitrine::cerberus
