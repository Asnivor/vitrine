// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/trs/tandy2k.cpp and src/devices/video/crt9007.cpp (the CRT9007's registers, how a row's
//               address is found, the attribute bits, the graphics board's planes and the palette)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::tandy2000 {

// The Tandy 2000's display. Text is 80 columns by 25 rows of 16 lines, which SMC's CRT9007 (the "VPAC") fetches from
// the main memory a row at a time, a word a character: the code, and attributes for the CRT9021 that makes the dots.
// The shapes are in 4K of memory of their own, which the ROM fills. A character is 8 dots, or 10 on the monochrome
// monitor at the faster dot clock. The graphics board has three planes of 640 by 400 and takes the screen over when it
// is switched on.
//
// The chips aren't followed dot by dot: a picture is drawn all at once as its last line ends, from the memory as it
// is then. Time is the processor's clocks; a picture is kFrameClocks of them (848 dots by 440 lines at 22.4 MHz).
class Video {
public:
  static constexpr int kFrameClocks = 133'257; // 8 MHz * 848 * 440 / 22.4 MHz
  static constexpr int kRows = 25;
  static constexpr int kColumns = 80;
  static constexpr int kRowLines = 16;
  static constexpr int kHeight = kRows * kRowLines;
  static constexpr int kBorderX = 16;
  static constexpr int kBorderY = 12;
  static constexpr int kMostWidth = kColumns * 10 + 2 * kBorderX;
  static constexpr int kViewHeight = kHeight + 2 * kBorderY;
  static constexpr std::size_t kShapeBytes = 0x2000;
  static constexpr std::size_t kPlaneBytes = 0x8000;
  static constexpr int kPlanes = 3;
  static constexpr int kNoPlane = 3; // nothing at E0000

  Video();

  void reset();
  // The CRT9007's registers, 00 to 3F.
  [[nodiscard]] std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  // The high byte of a write to the same ports: where the text is, and the dot clock.
  void write_address_control(std::uint8_t value);
  // Ports 180 to 18F: eight colours, each intensity, red, green and blue.
  void write_palette(int index, std::uint8_t value) {
    palette_[static_cast<std::size_t>(index & 7)] = static_cast<std::uint8_t>(value & 0x0F);
  }
  // Port 1A0: the plane at E0000 in bits 0 to 2, if it is one alone, and the graphics board's picture in bit 5.
  void write_plane_control(std::uint8_t value);
  // Port 180: the board is there (bit 0 low) with three planes (bit 1).
  [[nodiscard]] static std::uint8_t board_status() { return 0x02; }
  [[nodiscard]] int cpu_plane() const { return cpu_plane_; }
  [[nodiscard]] std::span<std::uint8_t> plane(int index) {
    return std::span(planes_).subspan(static_cast<std::size_t>(index) * kPlaneBytes, kPlaneBytes);
  }
  [[nodiscard]] std::span<std::uint8_t> planes() { return planes_; }
  [[nodiscard]] std::span<std::uint8_t> shapes() { return shapes_; }

  // Up to `now`. `memory` is the main memory, from address 0.
  void run_to(std::int64_t now, std::span<const std::uint8_t> memory);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  // The CRT9007's INT pin.
  [[nodiscard]] bool interrupt() const { return (status_ & 0x80) != 0; }

  [[nodiscard]] std::span<const std::uint32_t> picture() const { return pixels_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] static int pitch() { return kMostWidth; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kPicture, kBeforeSync, kSync };

  [[nodiscard]] std::int64_t line_time(int line) const;
  void draw(std::span<const std::uint8_t> memory);
  void draw_text(std::span<const std::uint8_t> memory);
  void draw_graphics();
  [[nodiscard]] std::uint32_t colour(int index) const;

  std::array<std::uint8_t, 0x40> regs_{};
  std::uint8_t status_ = 0;
  bool started_ = false;
  bool odd_field_ = false;
  std::uint8_t text_base_ = 0; // A15 to A19 of the text
  bool fast_clock_ = false;
  bool eight_dots_ = true;
  std::uint8_t plane_control_ = 0;
  int cpu_plane_ = kNoPlane;
  std::array<std::uint8_t, 8> palette_{};

  std::vector<std::uint8_t> shapes_;
  std::vector<std::uint8_t> planes_;
  std::vector<std::uint32_t> pixels_;
  int width_ = kColumns * 8 + 2 * kBorderX;

  std::int64_t frame_start_ = 0;
  std::int64_t next_event_ = 0;
  Phase phase_ = Phase::kPicture;
  std::uint32_t frames_ = 0;
};

} // namespace vitrine::cores::tandy2000
