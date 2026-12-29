// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ncr/dmv.cpp (BSD-3-Clause, copyright-holders Sandro Ronco): what a character's
//               attribute bits are, and where the colour board's three planes lie

#pragma once

#include "common/rational.h"
#include "devices/video/upd7220/upd7220.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::dmv {

// The Decision Mate V's display: a uPD7220 with memory of its own, which the processors reach only through it. The
// monochrome board has 32K, in which text and graphics mix; the colour board has three planes of 32K (green, red and
// blue) and its characters carry their colours.
//
// Time is the Z80's cycles. The monitor shows 50 pictures a second whatever the uPD7220 is told, for the board's dot
// clock isn't in the documents at hand: a picture is 80,000 cycles, divided among the lines that the chip counts. The
// chip's own clock follows from that: two of its clocks to each word of a line. It draws only outside the picture
// when it is told to, so its clock must agree with the lines, or it would never find the time.
class Video {
public:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 400;
  static constexpr std::size_t kFontSize = 0x800;
  static constexpr std::size_t kPlaneWords = 0x4000;
  static constexpr std::size_t kMemoryWords = 0x10000;
  static constexpr std::int64_t kFrameCycles = 80'000; // of the Z80, at 50 Hz

  Video(bool colour, std::vector<std::uint8_t> font);

  void reset();
  // Port A0 (the status and the parameters) and A1 (the data read back and the commands).
  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  // Up to `time`; true when a picture has been finished.
  bool run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_line_at() const { return next_line_at_; }

  // kWidth by kHeight, without a border.
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  [[nodiscard]] static Rational refresh_rate() { return Rational{50, 1}; }
  // The monochrome monitor's phosphor.
  void set_phosphor(std::uint32_t colour) { ink_ = colour; }
  [[nodiscard]] bool colour() const { return colour_; }

  [[nodiscard]] std::span<std::uint8_t> memory();
  void sync_state(emu::StateArchive& archive);

  // The uPD7220's memory.
  [[nodiscard]] std::uint16_t gdc_read(std::uint32_t address) const;
  void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);

private:
  using Gdc = devices::Upd7220<Video>;

  [[nodiscard]] std::int64_t gdc_clock(std::int64_t time) const;
  [[nodiscard]] std::uint8_t status(std::int64_t time) const;
  void start_line();
  void start_field();
  void measure();
  void draw_line(int y);
  void draw_text(std::span<std::uint32_t> out, const Gdc::Line& line) const;
  void draw_image(std::span<std::uint32_t> out, const Gdc::Line& line) const;

  bool colour_;
  std::uint32_t address_mask_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint16_t> memory_;
  std::vector<std::uint32_t> pixels_;
  Gdc gdc_;

  // The raster.
  int lines_;
  int line_ = 0;
  std::int64_t line_at_ = 0;
  std::int64_t next_line_at_ = 0;
  std::int64_t line_fraction_ = 0;
  std::int64_t line_clock_ = 0; // the uPD7220's clock as the line began
  int line_clocks_ = 0;         // and how many of its clocks the line lasts
  bool frame_done_ = false;

  Gdc::Line shown_;
  int repeats_ = 0; // of the line shown, still to come

  std::uint32_t fields_ = 0;
  int cursor_fields_ = 0;
  bool cursor_phase_ = false;

  std::uint32_t ink_ = 0xFF40FF60;
};

} // namespace vitrine::cores::dmv
