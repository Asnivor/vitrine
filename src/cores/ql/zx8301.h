// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/sinclair/zx8301.cpp (the display modes and the control register)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::ql {

// The ZX8301: the beam, the picture and the turns the processor gets at the on-board RAM. Time is the CPU's clock,
// counted from the frame interrupt. A line is 40 slots of 12 cycles; the chip takes 32 of them on a visible line, each
// for four bytes (16 pixels at 10 MHz), and 8 on the others to refresh the RAM. Slot figures: docs/ql.md §4. It makes
// 312 lines at 50 Hz with 256 of picture, or 262 at 60 Hz with 192, as the program asks (docs/ql.md §3).
class Zx8301 {
public:
  static constexpr int kSlotCycles = 12;
  static constexpr int kLineCycles = 480;

  Zx8301();

  void reset();
  void write_control(std::uint8_t value) { control_ = value; }
  [[nodiscard]] std::uint8_t control() const { return control_; }

  [[nodiscard]] int frame_cycles() const { return (sixty_ ? 262 : 312) * kLineCycles; }
  [[nodiscard]] int cycle() const { return cycle_; }

  // The cycles an access to the RAM waits when it would begin `ahead` cycles from now (it may be negative).
  [[nodiscard]] int wait(int ahead) const {
    int at = cycle_ + ahead;
    if (at < 0) {
      at += frame_cycles();
    } else if (at >= frame_cycles()) {
      at -= frame_cycles();
    }
    const int late = at % kSlotCycles;
    return late != 0 && held(at) ? kSlotCycles - late : 0;
  }

  // Moves the beam on, drawing what it passes. True when the frame ends, which is the frame interrupt.
  bool advance(int cycles, std::span<const std::uint8_t> ram);

  [[nodiscard]] emu::VideoView video() const;
  void sync_state(emu::StateArchive& archive);

private:
  // The first line of the picture after the frame interrupt: 32 is measured; the 60 Hz figure is a guess that centres
  // it on a television.
  [[nodiscard]] int first_line() const { return sixty_ ? 44 : 32; }
  [[nodiscard]] int picture_lines() const { return sixty_ ? 192 : 256; }
  [[nodiscard]] int border_lines() const { return sixty_ ? 24 : 16; } // above and below
  [[nodiscard]] bool on_picture(int line) const {
    return line >= first_line() && line < first_line() + picture_lines();
  }
  [[nodiscard]] bool held(int at) const {
    const int slot = at % kLineCycles / kSlotCycles;
    return slot < (on_picture(at / kLineCycles) ? 32 : 8);
  }
  void draw_slot(int line, int slot, std::span<const std::uint8_t> ram);

  std::uint8_t control_ = 0;
  bool sixty_ = false; // taken from the control register between frames
  std::int32_t cycle_ = 0;
  std::int32_t next_slot_ = 0;
  std::uint32_t frames_ = 0;
  bool flashing_ = false;
  std::uint8_t flash_colour_ = 0;
  std::vector<std::uint32_t> screen_;
};

} // namespace vitrine::cores::ql
