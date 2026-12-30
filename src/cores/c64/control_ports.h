// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/settings.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace vitrine::cores::c64 {

// The paddles and 1351 mice in the control ports of a C64 or a C128, as the settings "port1" and "port2" have them.
class ControlPorts {
public:
  static void add_settings(emu::SettingsSchema& schema);
  static void add_bindings(std::map<std::string, std::string>& bindings);

  ControlPorts() = default;
  explicit ControlPorts(const emu::SettingsValues& sync);
  void add_controls(emu::ControllerDefinition& controls);

  struct Reading {
    std::uint8_t x = 0xFF, y = 0xFF; // the two pots, as the SID counts them
    std::uint8_t lines = 0;          // up, down, left, right and fire in bits 0-4: 1 is pressed
  };
  // Once a frame for each port: a mouse moves by it. Nothing for a joystick.
  std::optional<Reading> read(std::size_t port, const emu::InputFrame& input);

  // A mouse's position counters.
  [[nodiscard]] std::array<std::uint8_t, 2>& mouse_position(std::size_t port) { return ports_[port].position; }

private:
  enum class Kind : std::uint8_t { Joystick, Paddles, Mouse };
  struct Port {
    Kind kind = Kind::Joystick;
    std::size_t x = 0, y = 0, first = 0, second = 0; // its axes and its two buttons
    std::array<std::uint8_t, 2> position{};
  };
  std::array<Port, 2> ports_{};
};

// How the SID measures the pots, and the 4066 switch before it, which picks the port. Its data sheet has the registers
// change every 512 cycles: a round discharges the capacitors for 256 cycles, then counts for 256 while they charge
// through the pots, and the count is latched as the round ends.
class PotMeter {
public:
  void reset(std::uint64_t now);
  // Up to now, with the ports that CIA1's PA6 (port 1, bit 0 here) and PA7 (port 2, bit 1) select.
  void advance(std::uint64_t now, int select);
  void set(std::size_t port, std::uint8_t x, std::uint8_t y) { pots_[port] = {x, y}; } // advance() first
  [[nodiscard]] const std::array<std::uint8_t, 2>& latched() const { return latch_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::array<std::uint8_t, 2> selected(int select) const;

  std::array<std::array<std::uint8_t, 2>, 2> pots_{{{0xFF, 0xFF}, {0xFF, 0xFF}}}; // 0xFF: none plugged in
  std::array<std::uint8_t, 2> latch_{0xFF, 0xFF};                                 // POTX, POTY as read
  std::array<std::uint8_t, 2> pending_{0xFF, 0xFF};                               // the count under way
  std::uint64_t time_ = 0;                                                        // the cycle it has run to
};

} // namespace vitrine::cores::c64
