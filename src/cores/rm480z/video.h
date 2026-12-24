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

namespace vitrine::cores::rm480z {

// The 480Z's picture: 24 rows of 40 or 80 characters of 8x10 dots, 50 times a second, over the 16K of the option board's
// high resolution graphics: 640x192 in white, 320x192 in 4 colours or 160x96 in 16, of 8 on a colour monitor and of 256
// greys on a black-and-white one. The two sorts of monitor have sockets of their own, and don't show the same. Time is
// the CPU's 4 MHz clock from the start of the frame.
//
// Written from the service manual (Research Machines) and MAME's driver (src/mame/rm/rm480z_v.cpp, BSD-3-Clause, Robin
// Sergeant).
class Video {
public:
  enum class Monitor { kColour, kWhite, kGreen };

  static constexpr int kLineCycles = 256;
  static constexpr int kLines = 312;
  static constexpr int kFrameCycles = kLineCycles * kLines;
  static constexpr int kHeight = 240;
  static constexpr std::size_t kCharacterRomSize = 0x2000; // two sets of 256 characters of 16 bytes

  Video();

  void set_characters(std::span<const std::uint8_t, kCharacterRomSize> rom);
  void power_on();
  void reset();

  // Ports &00 to &17, with the column in the address's high half.
  [[nodiscard]] std::uint8_t read_text(int row, int column) const;
  void write_text(int now, int row, int column, std::uint8_t value);
  void set_text_mode(int now, bool eighty_columns, bool second_set);

  // Ports &38 to &3B.
  [[nodiscard]] std::uint8_t read_graphics(int now, int reg) const;
  void write_graphics(int now, int reg, std::uint8_t value);

  [[nodiscard]] static bool frame_blanking(int now) { return now / kLineCycles >= kHeight; }
  [[nodiscard]] static bool line_blanking(int now) { return now % kLineCycles >= kShownCycles; }

  [[nodiscard]] std::span<std::uint8_t> text() { return text_; }
  [[nodiscard]] std::span<std::uint8_t> graphics() { return graphics_; }

  void run_until(int now);
  void end_frame();
  void set_render(bool on) { render_ = on; }
  void set_monitor(Monitor monitor);

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kWidth = 640;
  static constexpr int kRows = 24;
  static constexpr int kColumns = 80;
  static constexpr int kRowLines = 10;
  static constexpr int kCellDots = 8;
  static constexpr int kCellCycles = 2;
  static constexpr int kCellsPerLine = kLineCycles / kCellCycles;
  static constexpr int kShownCycles = kColumns * kCellCycles;
  static constexpr std::size_t kGraphicsSize = 0x4000;
  static constexpr std::size_t kGraphicsColours = 16;
  static constexpr std::size_t kNowhere = SIZE_MAX;

  [[nodiscard]] std::size_t graphics_place() const;
  [[nodiscard]] std::uint32_t grey(int level) const;
  [[nodiscard]] std::uint32_t graphics_pixel(std::uint8_t value) const;
  void draw_cell(int line, int column);
  void draw_graphics(int line, int column, std::uint32_t* out) const;
  void draw_text(int line, int column, std::uint32_t* out) const;

  std::array<std::uint8_t, kCharacterRomSize> rom_{};
  std::array<std::uint8_t, kRows * kColumns> text_{};
  std::array<std::uint8_t, kGraphicsSize> graphics_{};
  std::array<std::uint8_t, kGraphicsColours> palette_{};
  std::array<std::uint32_t, kGraphicsColours> palette_pixels_{};

  bool eighty_ = false;
  bool second_set_ = false; // of characters: the codes from &80 are the others in reverse, not blocks
  std::uint8_t graphics_y_ = 0;
  std::uint8_t graphics_x_ = 0;
  std::uint8_t graphics_mode_ = 0; // as last written to port &3A with bit 7 clear
  std::uint8_t graphics_control_ = 0;
  bool graphics_shown_ = false;

  Monitor monitor_ = Monitor::kColour;
  bool render_ = true;
  int cell_ = 0; // of the frame, the next to draw
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::rm480z
