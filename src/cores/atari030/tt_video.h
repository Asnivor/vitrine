// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::atari030 {

// What the beam has just done, as a video chip's step() tells the board.
struct BeamEvents {
  bool line = false;    // a new line: the horizontal blank interrupt
  bool field = false;   // a new field: the vertical blank interrupt, and the end of the picture
  bool display = false; // the display enable line has changed
};

// The TT's shifter with the beam that drives it: the ST's three modes doubled onto a VGA raster, TT medium (640 x 480 in
// 16 colours), TT low (320 x 480 in 256) and TT high (1280 x 960, monochrome only), from a palette of 4096 colours.
//
// Written from Hatari 2.6.1 src/video.c, src/screen.c and src/ioMemTabTT.c (registers and conversions; GPL-2.0-or-later)
// and Atari's TT030 Hardware Reference Manual. A line is drawn as its display ends, with the registers as they are then.
class TtVideo {
public:
  static constexpr int kWidth = 704; // the VGA modes with a border of black
  static constexpr int kHeight = 512;
  static constexpr int kHighWidth = 1344;
  static constexpr int kHighHeight = 992;

  TtVideo();
  void reset(std::int64_t now);

  [[nodiscard]] std::int64_t next_event() const { return next_; }
  // Does what is due at next_event().
  BeamEvents step(std::span<const std::uint8_t> ram);
  [[nodiscard]] bool display() const { return display_; }

  // The registers, by their offset from FF8200 (to FF827F) and the TT palette's from FF8400 (to FF85FF).
  [[nodiscard]] std::uint8_t read(int offset, std::int64_t now) const;
  void write(int offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_palette(int offset) const;
  void write_palette(int offset, std::uint8_t value);

  // The mode as the picture is now.
  [[nodiscard]] bool high() const { return mode() == kTtHigh; }
  // The signal's rates, in hundredths of a hertz.
  [[nodiscard]] std::int64_t line_rate() const;
  [[nodiscard]] std::int64_t field_rate() const;

  [[nodiscard]] const std::uint32_t* pixels() const { return screen_.data(); }
  void blank();

  void sync_state(emu::StateArchive& archive);

private:
  enum Mode { kStLow, kStMedium, kStHigh, kTtMedium = 4, kTtHigh = 6, kTtLow = 7 };
  struct Timing {
    int line; // master clocks
    int lines;
    int display_start;
    int display_length;
    int first_line;
    int display_lines;
    int bytes; // of memory a line
    bool doubled;
  };

  [[nodiscard]] int mode() const { return shift_ >> 8 & 7; }
  [[nodiscard]] Timing timing() const;
  [[nodiscard]] std::uint32_t colour(int index) const;
  [[nodiscard]] int st_entry(int offset) const { return (shift_ & 15) * 16 + (offset - 0x40) / 2; }
  void draw_line(std::span<const std::uint8_t> ram, const Timing& now, int row);
  void schedule();
  void set_shift(int value);

  enum class Phase : std::uint8_t { Start, Display, End };

  std::vector<std::uint32_t> screen_;
  std::array<std::uint16_t, 256> palette_{};
  std::uint16_t shift_ = 0;     // FF8262
  std::uint32_t base_ = 0;      // the screen's address
  std::uint32_t address_ = 0;   // of the line being shown
  std::uint8_t sync_ = 0;
  std::array<std::uint8_t, 2> scroll_{}; // FF8264, which nothing here uses
  Phase phase_ = Phase::Start;
  int line_ = 0;
  bool display_ = false;
  std::int64_t line_start_ = 0;
  std::int64_t next_ = 0;
};

} // namespace vitrine::cores::atari030
