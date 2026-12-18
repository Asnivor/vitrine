// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::cores::fm7 {

// The undumped MB88401 encoder, sampled at the frame boundary. Both CPUs
// see the same nine-bit character latch. BREAK has a separate FIRQ line.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller, bool av);
  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> layout() const;
  int sample(const emu::InputFrame& input);
  bool caps_led() const { return caps_; }
  bool kana_led() const { return kana_; }
  bool breaking() const;
  void reset_encoder();
  void transmit(std::uint8_t data, std::int64_t now);
  std::uint8_t receive(bool effects);
  std::uint8_t status(std::int64_t now) const;
  std::uint8_t stick(int player) const { return sticks_[player]; }
  void sync_state(emu::StateArchive& archive);

private:
  bool av_;
  std::array<std::size_t, 99> buttons_{};
  std::array<std::uint8_t, 99> held_{};
  std::array<std::size_t, 12> pads_{};
  std::array<std::uint8_t, 2> sticks_{};
  bool caps_ = false, kana_ = false;
  int repeat_ = 0, delay_ = 0;
  int initial_ = 42, interval_ = 4, command_ = -1, remaining_ = 0, responses_ = 0;
  bool repeating_ = true;
  std::int64_t acknowledge_ = 0;
  std::uint8_t format_ = 0, screen_ = 0;
  std::array<std::uint8_t, 7> clock_{};
  std::array<std::uint8_t, 7> reply_{};
};
} // namespace vitrine::cores::fm7
