// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::oric {

// The Oric's ULA (HCS 10017), the video half: its counters, its serial attributes and its two fetches a
// microsecond, a cycle at a time (see docs/oric.md, "The ULA"). The timing is the reconstruction in the
// FPGA ULA of the Oric MiSTer core (rtl/ula.vhd: seilebost's model as rewritten by d18c7db, from Mike Brown's
// unofficial ULA guide), BSD-licensed, read for its behaviour:
//
// - a line is 64 cycles of the 1 MHz clock; the horizontal counter H fetches column H (0-39) and its six
//   pixels go out in the next cycle, so the picture is H 1-40; HSYNC is H 49-53, and from H 49 the line's
//   attributes go back to white ink, black paper and the standard, single-height, steady style;
// - a field is 312 lines (50 Hz) or 264 (60 Hz, as Oricutron, MAME and Clock Signal count it), chosen by the mode
//   attribute as each line ends; lines 0-223 are the picture, VSYNC four lines from 256 (50 Hz) or 234 (Clock
//   Signal's places; the MiSTer core has two lines from 258 or 241);
// - each cycle the ULA reads RAM twice before the 6502's half (phase 1: the character or HIRES byte, phase
//   2: the pattern), so a write by the CPU in a cycle is seen from the next;
// - a byte with bits 5 and 6 clear is an attribute: it takes effect for its own cell (drawn in paper) and
//   on, only inside the picture (none in the borders or the blanked lines, the mode included);
// - HIRES is only for lines 0-199 (A000 + 40 a line); 200-223 are always text, from BB80 + 40 a row; the
//   character set is B400 (alternate B800), or 9800 (9C00) with the HIRES mode bit set;
// - bit 7 of any byte inverts its cell; blinking cells show paper while bit 4 of the field counter is set.
class Ula {
public:
  static constexpr int kCyclesPerLine = 64;
  static constexpr int kLines50 = 312;
  static constexpr int kLines60 = 264;
  static constexpr int kPictureLines = 224;
  // VSYNC's first line (four lines: Oricutron measured 260 us on CB1; Clock Signal's 256-259 and 234-237)
  static constexpr int kVsync50 = 256, kVsync60 = 234;
  static constexpr int kPixelsPerCycle = 6;
  static constexpr int kLinePixels = kCyclesPerLine * kPixelsPerCycle;  // 384
  // the buffer of the raw signal: every pixel of every line (the 60 Hz field fits inside)
  static constexpr int kBufferLines = kLines50;

  // The mode attribute's bits, and the style's.
  enum : std::uint8_t { kMode50Hz = 0x02, kModeHires = 0x04, kStyleAlt = 0x01, kStyleDouble = 0x02, kStyleBlink = 0x04 };

  void reset();

  // One cycle: the fetches of column H (from `ram`, an address masked by `ram_mask`: the 16K Oric's
  // chips see A0-A13), and the previous column's six pixels out, as palette indices 0-7 (8: blanked, the
  // black of the borders and sync). Returns true when the field ended with this cycle.
  bool cycle(const std::uint8_t* ram, std::uint16_t ram_mask);

  [[nodiscard]] int h() const { return h_; }
  [[nodiscard]] int v() const { return v_; }
  [[nodiscard]] int field_lines() const { return field_lines_; }
  [[nodiscard]] bool hsync() const { return h_ >= 49 && h_ <= 53; }
  [[nodiscard]] bool vsync() const {
    const int first = field_lines_ == kLines50 ? kVsync50 : kVsync60;
    return v_ >= first && v_ < first + 4;
  }
  // the pixels put out this cycle (valid after cycle())
  [[nodiscard]] const std::array<std::uint8_t, kPixelsPerCycle>& pixels() const { return out_; }
  [[nodiscard]] std::uint8_t mode() const { return mode_; }
  [[nodiscard]] std::uint32_t field_count() const { return flash_; }

  // The byte its last fetch left on the RAM's data bus: what the 6502 reads where nothing answers (the Telestrat's
  // empty cartridge banks; its owner keeps it in the state).
  std::uint8_t bus = 0;

  void sync_state(emu::StateArchive& ar);

private:
  // the cell fetched this cycle, to be shown in the next
  std::array<std::uint8_t, kPixelsPerCycle> next_{};
  std::array<std::uint8_t, kPixelsPerCycle> out_{};
  int h_ = 0;
  int v_ = 0;
  int field_lines_ = kLines50;
  std::uint8_t ink_ = 7, paper_ = 0, style_ = 0, mode_ = kMode50Hz;
  std::uint32_t flash_ = 0;  // fields since power-on (bit 4 blinks)
};

} // namespace vitrine::cores::oric
