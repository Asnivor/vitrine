// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::primo {

// The adapter for two joysticks on the B series' socket: a counter (74LS93), clocked by one of the machine's outputs,
// chooses the contact that both sticks' multiplexers (74LS151) answer with. A monostable (74LS123) holds the counter at
// zero until the clock's first rising edge, and again once the clock has rested for a third of a millisecond.
class Joysticks {
public:
  static constexpr std::size_t kSticks = 2;

  void add_buttons(emu::ControllerDefinition& controller);
  void sample(const emu::InputFrame& input);

  void clock(bool level, std::int64_t now);
  // The lines read: high while the chosen contact is open.
  [[nodiscard]] bool line(std::size_t stick, std::int64_t now);

  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  void time_out(std::int64_t now);

  std::array<std::size_t, kSticks * 5> buttons_{};
  std::array<std::uint8_t, kSticks> contacts_{}; // closed ones, by multiplexer input
  bool level_ = false;
  std::uint8_t count_ = 0;
  std::int64_t clears_at_ = 0;
};

} // namespace vitrine::cores::primo
