// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::x68000 {

// What is plugged into the two joystick ports: Atari-type sticks with two triggers, or Mega Drive six-button pads on
// Capcom's CPSF-MD adapter, which passes the pad's select line to the port's common pin. Time is 200 MHz ticks.
class Gamepads {
public:
  enum class Kind { None, Joystick, SixButton };

  Gamepads(emu::ControllerDefinition& controller, Kind first, Kind second);

  void reset();
  void update(const emu::InputFrame& input);
  // A port's pins as the 8255 reads them: bits 0-3 up, down, left, right, 5 and 6 triggers A and B, all active low.
  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  // The port's common pin, from the 8255's port C.
  void set_common(int port, bool high, std::int64_t time);
  // Port 1's trigger pins pulled down by the computer.
  void pull_triggers(bool a, bool b) { pulled_ = static_cast<std::uint8_t>((a ? 0x20 : 0) | (b ? 0x40 : 0)); }

  void sync_state(emu::StateArchive& archive);

  static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kButtons = 12;

  std::array<Kind, 2> kinds_;
  std::array<std::array<std::size_t, kButtons>, 2> controls_{};
  std::array<std::uint16_t, 2> pressed_{};
  std::array<bool, 2> common_{};
  std::array<std::uint8_t, 2> strobes_{};
  std::array<std::int64_t, 2> strobe_time_{};
  std::uint8_t pulled_ = 0;
};

} // namespace vitrine::cores::x68000
