// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::pc98 {

// The keyboard at the level of its serial link: make and break codes up at 19,200 baud, and a reset (or, on the later
// keyboards, commands) down. Codes and repeat times are from MAME's nec/pc98_kbd.cpp, and the way a repeat is sent, a
// break and then a make, and the later keyboards' answers from Neko Project II's keystat.c. Time is master ticks.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  // `commands`: it answers commands, as those from 1988 on do.
  Keyboard(emu::ControllerDefinition& controller, bool commands);

  void reset(std::int64_t time);
  void update(const emu::InputFrame& input);
  // The next code, if one is due and the computer will take it; otherwise -1. Call it at next_event().
  int send(std::int64_t time, bool allowed);
  void command(std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> keyboard_layout() const override;
  emu::KeyboardStyle keyboard_style() const override { return {"pc98"}; }
  std::vector<std::string> lit_keys() const override;

private:
  static constexpr int kQueueSize = 64;

  void push(int code);
  [[nodiscard]] bool locks(std::size_t code) const { return code == kCaps || code == kKana; }

  static constexpr std::size_t kCaps = 0x71;
  static constexpr std::size_t kKana = 0x72;

  bool commands_;
  std::array<std::size_t, 128> buttons_{};
  std::array<bool, 128> down_{};
  std::array<std::uint8_t, kQueueSize> queue_{};
  int queue_head_ = 0;
  int queue_count_ = 0;
  int repeating_ = -1;
  std::int64_t repeat_time_ = 0;
  std::int64_t next_event_ = 0;
  int repeat_delay_ms_ = 500;
  int awaiting_ = 0; // the command whose parameter comes next
  bool repeats_ = true;
  bool caps_ = false;
  bool kana_ = false;
};

} // namespace vitrine::cores::pc98
