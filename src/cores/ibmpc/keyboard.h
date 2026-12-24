// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/keyboard_layouts.h"
#include "cores/ibmpc/time.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {

// A keyboard with its own 8048, at the level of its serial line: a scan code for each press and, with the top bit set,
// each release, eight data bits after a start bit. A PC or XT holds the clock line low to reset it, and the data line
// low for as long as it hasn't taken the last code. The PCjr's sends its codes by another line (JrKeyboardLine), which
// tells this class when it can take the next. The enhanced keyboard's later keys send E0h first, and Print Screen and
// Pause more than that.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  // The Amstrads' joystick and mouse buttons are keys of the keyboard's.
  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind, bool joystick);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);
  // The clock line as the computer drives it.
  void set_clock(bool high, std::int64_t time);
  // Whether the computer lets another code come.
  void set_ready(bool ready, std::int64_t time);
  // A code that has arrived by now, or -1. Call it at next_event().
  int receive(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  // The keys that are down, by scan code, for a keyboard whose own controller is run (the M24's).
  [[nodiscard]] std::span<const bool> held() const { return down_; }

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> keyboard_layout() const override { return keyboard_rows(kind_); }
  emu::KeyboardStyle keyboard_style() const override { return {"ibmpc"}; }

private:
  // The 8048 keeps sixteen codes; when they are full it sends FF for the lost ones.
  static constexpr int kQueueSize = 16;

  void push(std::uint8_t code);
  void send(std::size_t place, bool down);
  void schedule(std::int64_t time);

  KeyboardKind kind_;
  // One more than each control's number, by scan code; the enhanced keyboard's later keys have places of their own.
  std::array<std::size_t, 128> buttons_{};
  std::array<bool, 128> down_{};
  std::array<std::uint8_t, kQueueSize> queue_{};
  int queue_head_ = 0;
  int queue_count_ = 0;
  int sending_ = -1; // the code on the line
  int repeating_ = 0;
  std::int64_t repeat_time_ = kNever;
  std::int64_t sent_time_ = kNever;
  std::int64_t reset_time_ = kNever; // when the self-test is over
  std::int64_t clock_low_since_ = kNever;
  std::int64_t next_event_ = kNever;
  bool ready_ = true;
};

} // namespace vitrine::cores::ibmpc
