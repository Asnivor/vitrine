// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/ppu/counter/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Where the Super Nintendo's beam is, in clocks of the crystal: 1364 a line, 4 a dot. The picture chips and the
// processor each keep one, as in the console.
class SnesBeam {
public:
  static constexpr int kLineClocks = 1364;
  static constexpr int kNtscLines = 262;
  static constexpr int kPalLines = 312;
  static constexpr int kInterlaceLine = 128; // where each asks whether the picture is interlaced

  explicit SnesBeam(bool pal) : pal_(pal), lines_(normal_lines()) {}

  void reset() { *this = SnesBeam(pal_); }

  // Two clocks. True where a line begins.
  bool tick() {
    clock_ += 2;
    if (clock_ != length_) {
      return false;
    }
    last_length_ = length_;
    clock_ = 0;
    begin_line();
    return true;
  }

  // Until the next line begins.
  [[nodiscard]] int clocks_left() const { return length_ - clock_; }
  // Within a line: fewer than clocks_left().
  void skip(int clocks) { clock_ += clocks; }

  // At kInterlaceLine: the first field of an interlaced picture has a line more.
  void set_interlaced(bool on) {
    interlaced_ = on;
    lines_ += on && !field_ ? 1 : 0;
  }

  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int clock() const { return clock_; }
  [[nodiscard]] bool field() const { return field_; }
  // The same some clocks ago.
  [[nodiscard]] int line_before(int clocks) const {
    if (clocks <= clock_) {
      return line_;
    }
    return line_ > 0 ? line_ - 1 : last_lines_ - 1;
  }
  [[nodiscard]] int clock_before(int clocks) const {
    return clocks <= clock_ ? clock_ - clocks : clock_ + last_length_ - clocks;
  }

  // Dots 323 and 327 last six clocks, except in the short line.
  [[nodiscard]] int dot() const {
    constexpr int kFirstLong = 1292;
    constexpr int kSecondLong = 1310;
    if (length_ == kLineClocks - 4) {
      return clock_ >> 2;
    }
    return (clock_ - (clock_ > kFirstLong ? 2 : 0) - (clock_ > kSecondLong ? 2 : 0)) >> 2;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("snes_beam", 1, [&] {
      archive.sync("line", line_);
      archive.sync("clock", clock_);
      archive.sync("lines", lines_);
      archive.sync("length", length_);
      archive.sync("last_lines", last_lines_);
      archive.sync("last_length", last_length_);
      archive.sync("field", field_);
      archive.sync("interlaced", interlaced_);
    });
  }

private:
  [[nodiscard]] int normal_lines() const { return pal_ ? kPalLines : kNtscLines; }

  // So that the lines fit the colour carrier, one is shorter in NTSC and one longer in PAL.
  void begin_line() {
    constexpr int kShortLine = 240;
    constexpr int kLongLine = 311;
    if (++line_ == lines_) {
      last_lines_ = lines_;
      lines_ = normal_lines();
      line_ = 0;
      field_ = !field_;
    }
    length_ = kLineClocks;
    if (!pal_ && !interlaced_ && field_ && line_ == kShortLine) {
      length_ -= 4;
    } else if (pal_ && interlaced_ && field_ && line_ == kLongLine) {
      length_ += 4;
    }
  }

  bool pal_;
  bool field_ = false;
  bool interlaced_ = false;
  std::int32_t line_ = 0;
  std::int32_t clock_ = 0;
  std::int32_t lines_;
  std::int32_t length_ = kLineClocks;
  std::int32_t last_lines_ = 0;
  std::int32_t last_length_ = 0;
};

} // namespace vitrine::devices
