// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pmd85 {

// What the two highest bits of a byte of the picture become.
enum class Display : std::uint8_t {
  kTelevision, // bit 6 dims the six dots, bit 7 makes them blink
  kRgb,        // the RGB socket's four colours
  kColorAce,   // the ColorACE adapter's eight, from the bytes of two lines
};

// The picture: 256 lines of 48 bytes, each six dots and two attribute bits, in a black border. The video logic reads a
// byte every two clocks, 64 to a line, from the start of the frame; it is drawn that way, so that a program may change
// the memory behind the beam.
class Video {
public:
  static constexpr int kClocksPerByte = 2;
  static constexpr int kLineBytes = 64;
  static constexpr int kLines = 320;
  static constexpr int kFrameClocks = kLines * kLineBytes * kClocksPerByte;
  static constexpr int kPictureBytes = 48;
  static constexpr int kPictureLines = 256;
  static constexpr int kDotsPerByte = 6;
  static constexpr int kBorder = 16;
  static constexpr int kWidth = kPictureBytes * kDotsPerByte + 2 * kBorder;
  static constexpr int kHeight = kPictureLines + 2 * kBorder;
  static constexpr std::size_t kMemorySize = 0x4000;

  // `new_colours` for the PMD 85-3, whose RGB socket has other colours.
  explicit Video(bool new_colours);

  void set_display(Display display) { display_ = display; }
  void power_on();
  void begin_frame() { place_ = 0; }
  // Draws what the beam has passed by `clock` (of the frame) from the 16K of the picture's memory.
  void draw_until(int clock, std::span<const std::uint8_t> memory);
  // The frame is over: the blinking dots' counter goes on.
  void end_frame();

  [[nodiscard]] const std::uint32_t* pixels() const { return framebuffer_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint32_t colour(int line, int column, std::span<const std::uint8_t> memory) const;

  std::vector<std::uint32_t> framebuffer_;
  Display display_ = Display::kTelevision;
  bool new_colours_;
  int place_ = 0; // the next byte to draw, of the frame's
  int blink_frames_ = 0;
};

} // namespace vitrine::cores::pmd85
