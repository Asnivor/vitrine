// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, AJR
// Derived from: MAME @ db241df3f0 src/mame/heathzenith/z100.cpp (the video board)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::z100 {

// The Z-100's video board: three planes of dots, blue, red and green, that a 6845 reads as if they were characters of
// nine lines. The processors see each plane through a PROM that turns the 6845's order into one line after another.
class Video {
public:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 225;
  static constexpr std::size_t kPlaneBytes = 0x10000;
  // A cell of eight dots, at 14.112 MHz, in the processor's clocks.
  static constexpr int kCellClocksNumerator = 1250;
  static constexpr int kCellClocksDenominator = 441;

  // `large`: 64K a plane, not 32K. `mapping`: the PROM.
  Video(bool large, std::span<const std::uint8_t> mapping);

  void power_on();
  void reset();
  void run_to(std::int64_t clock);

  // From C0000, 128 bytes a line.
  [[nodiscard]] std::uint8_t read(std::uint32_t offset) const { return planes_[place(offset)]; }
  void write(std::uint32_t offset, std::uint8_t value);

  // The board's 6821: port A's and B's outputs, and whether the planes are to be filled.
  void set_control(std::uint8_t value) { control_ = value; }
  void set_first_line(std::uint8_t value) { first_line_ = value; }
  void fill(std::uint8_t value);

  void write_index(std::uint8_t value) { crtc_.write_index(value); }
  void write_data(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] bool vertical_sync() const { return crtc_.vsync(); }

  // By dot: blue is bit 0, red bit 1, green bit 2.
  void set_colours(const std::array<std::uint32_t, 8>& colours);
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return pixels_; }
  [[nodiscard]] std::span<std::uint8_t> planes() { return planes_; }

  void sync_state(emu::StateArchive& archive);

  // The CRTC's listener.
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

private:
  static constexpr int kPlanes = 3;

  [[nodiscard]] std::size_t place(std::uint32_t offset) const;
  void next_cell();
  void draw_cell();
  void end_field();
  void colour_picture();

  bool large_;
  std::span<const std::uint8_t> mapping_;
  std::vector<std::uint8_t> planes_ = std::vector<std::uint8_t>(kPlaneBytes * kPlanes);
  devices::Crtc6845<Video> crtc_;
  std::uint8_t control_ = 0xFF; // every bit is active low
  std::uint8_t first_line_ = 0;

  std::int64_t cells_ = 0;
  int x_ = 0;
  int line_ = 0;
  bool drawn_ = false; // something has been, on this line
  bool hsync_ = false;
  bool vsync_ = false;
  std::array<std::uint32_t, 8> colours_{};
  std::vector<std::uint8_t> screen_; // colour numbers, as the beam draws them
  std::vector<std::uint8_t> shown_;  // and as the last field left them
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::z100
