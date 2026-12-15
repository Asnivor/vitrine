// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/core.h"

#include <array>

namespace vitrine::cores::x1 {

// The undumped 8048 handles the keyboard, clock, TV and cassette transport.
// The host supplies one input sample per frame and reads replies through port 1900.
class SubCpu {
public:
  explicit SubCpu(emu::ControllerDefinition& controller);
  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> layout() const;
  void sample(const emu::InputFrame& input);
  void reset();
  void write(std::uint8_t value, devices::TapeDeck& deck);
  std::uint8_t read();
  bool empty() const { return remaining_ == 0; }
  bool interrupt() const { return pending_; }
  std::uint8_t acknowledge();
  bool tape_test();
  [[nodiscard]] bool caps_led() const { return caps_; }
  [[nodiscard]] bool kana_led() const { return kana_; }
  void transport(devices::TapeDeck& deck, std::int64_t cycle);
  std::uint8_t joystick(int player) const { return sticks_[player]; }
  void sync_state(emu::StateArchive& archive);

private:
  void keyboard_reply();
  std::array<int, 512> buttons_{};
  std::array<std::array<std::size_t, 6>, 2> stick_buttons_{};
  std::array<std::uint8_t, 2> sticks_{};
  std::array<std::uint8_t, 3> game_{};
  std::array<std::uint8_t, 6> reply_{};
  std::array<std::uint8_t, 6> calendar_{1, 0x15, 0x82};
  std::array<std::uint8_t, 48> timers_{};
  int ticks_ = 0, position_ = 0, remaining_ = 0, parameter_ = 0;
  std::uint8_t command_ = 0, vector_ = 0, tape_ = 0, tv_ = 0;
  std::uint8_t key_ = 0, modifiers_ = 0xFF;
  bool pending_ = false, stopped_ = false;
  bool caps_ = false, kana_ = false, caps_held_ = false, kana_held_ = false;
};

} // namespace vitrine::cores::x1
