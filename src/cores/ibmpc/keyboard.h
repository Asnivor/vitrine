// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {

// The 83-key keyboard of the PC and XT with its own 8048, at the level of its serial line: a scan code for each press
// and, with the top bit set, each release, eight data bits after a start bit. The computer holds the clock line low to
// reset it, and the data line low for as long as it hasn't taken the last code.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);
  // The clock line as the computer drives it.
  void set_clock(bool high, std::int64_t time);
  // Whether the computer lets another code come.
  void set_ready(bool ready, std::int64_t time);
  // A code that has arrived by now, or -1. Call it at next_event().
  int receive(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> keyboard_layout() const override;
  emu::KeyboardStyle keyboard_style() const override { return {"ibmpc"}; }

private:
  // The 8048 keeps sixteen codes; when they are full it sends FF for the lost ones.
  static constexpr int kQueueSize = 16;

  void push(std::uint8_t code);
  void schedule(std::int64_t time);

  std::array<std::size_t, 128> buttons_{}; // by scan code, one more than the control's number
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
