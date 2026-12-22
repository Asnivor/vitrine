// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME src/mame/sinclair/zx8301.cpp (the display modes and the control register)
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
// for four bytes (16 pixels at 10 MHz), and 8 on the others to refresh the RAM. Slot figures: docs/ql.md §4.
class Zx8301 {
public:
  static constexpr int kSlotCycles = 12;
  static constexpr int kLineCycles = 480;
  static constexpr int kVisibleLines = 256;

  explicit Zx8301(bool ntsc);

  void reset();
  void write_control(std::uint8_t value) { control_ = value; }
  [[nodiscard]] std::uint8_t control() const { return control_; }

  [[nodiscard]] int frame_cycles() const { return lines_ * kLineCycles; }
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
  [[nodiscard]] bool held(int at) const {
    const int line = at / kLineCycles - first_line_;
    const int slot = at % kLineCycles / kSlotCycles;
    return slot < (line >= 0 && line < kVisibleLines ? 32 : 8);
  }
  void draw_slot(int line, int slot, std::span<const std::uint8_t> ram);

  int lines_;
  int first_line_;
  int top_;
  int height_;
  int virtual_width_;
  int virtual_height_;
  std::uint8_t control_ = 0;
  std::int32_t cycle_ = 0;
  std::int32_t next_slot_ = 0;
  std::uint32_t frames_ = 0;
  bool flashing_ = false;
  std::uint8_t flash_colour_ = 0;
  std::vector<std::uint32_t> screen_;
};

} // namespace vitrine::cores::ql
