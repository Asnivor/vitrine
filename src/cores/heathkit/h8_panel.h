// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/panel_strip.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::heathkit {

// The H8's front panel: nine octal digits, sixteen keys, four lamps and a beeper, with the 2 ms clock that interrupts
// the processor to keep them going, and the logic that stops a program after one instruction. The monitor ROM does the
// rest.
//
//   port &F0 written: the digit (0 to 3), instruction stepping off (4), MON lamp off (5), clock on (6), beeper off (7)
//            read:    the key held
//   port &F1 written: the digit's segments, lit for a 0
//
// Times are clocks of `clock_hz`.
class H8Panel {
public:
  H8Panel(emu::ControllerDefinition& controller, int clock_hz, std::vector<std::uint8_t> font);

  void reset();
  void sample(const emu::InputFrame& input);
  // Two keys together with 0 have wires of their own: the processor's reset, and a call of the monitor.
  [[nodiscard]] bool reset_pressed() const { return reset_pressed_; }

  // Runs the clock and the beeper to a time.
  void run_to(std::int64_t clock) {
    while (clock >= next_tick_) {
      clock_interrupt_ = clock_interrupt_ || clock_on_;
      next_tick_ += tick_clocks_;
    }
  }
  [[nodiscard]] bool speaker(std::int64_t clock) const { return beeping_ && clock / half_wave_clocks_ % 2 != 0; }

  [[nodiscard]] std::uint8_t read_keys() const;
  void write_control(std::uint8_t value, std::int64_t clock);
  void write_segments(std::uint8_t value, std::int64_t clock);

  // An instruction is about to be fetched.
  void instruction(bool interrupts_enabled) {
    instruction_seen_ = true;
    if (stepping_) {
      step_interrupt_ = step_interrupt_ || !was_disabled_;
      was_disabled_ = !interrupts_enabled;
    }
  }
  // Level 1, from the clock or the keys, and level 2, from the stepping.
  [[nodiscard]] bool clock_interrupt() const { return clock_interrupt_ || call_pressed_; }
  [[nodiscard]] bool step_interrupt() const { return step_interrupt_; }

  // Draws the panel as it is at a time: PanelStrip's dots.
  void draw(std::int64_t clock, bool interrupts_enabled, std::span<std::uint32_t> out);
  // The keys, beside another keyboard's rows.
  [[nodiscard]] std::vector<emu::KeyboardRow> layout_beside(std::vector<emu::KeyboardRow> rows) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDigits = 9;

  struct Digit {
    std::uint8_t segments = 0; // a bit for each that is lit
    std::int64_t lit_until = 0;
  };

  void light_digit(std::int64_t clock);
  void draw_digit(int left, int segments, std::span<std::uint32_t> out) const;

  MatrixKeyboard keys_;
  PanelStrip strip_;
  const int tick_clocks_;
  const int half_wave_clocks_;
  const std::int64_t afterglow_;

  bool reset_pressed_ = false;
  bool call_pressed_ = false;
  std::array<Digit, kDigits> digits_{};
  int digit_ = 0; // the one chosen, from 1; 0 for none
  std::uint8_t segments_ = 0;
  bool monitor_lamp_ = false;
  bool beeping_ = false;
  bool clock_on_ = true;
  bool clock_interrupt_ = false;
  bool stepping_ = false;
  bool was_disabled_ = true;
  bool step_interrupt_ = false;
  bool instruction_seen_ = false; // since the last picture
  std::int64_t next_tick_;
};

} // namespace vitrine::cores::heathkit
