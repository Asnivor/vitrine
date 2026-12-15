// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <map>

namespace vitrine::cores::crvision {

// The console encodes each hand key on two wires. The Laser scans a separate 8 by 8 keyboard.
// Sample once per frame and combine the active-low rows selected by the PIA on each read.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, bool laser, bool manager);
  void poll(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t read(std::uint8_t select, bool keyboard) const;
  [[nodiscard]] const std::vector<emu::KeyboardRow>& rows() const { return rows_; }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  struct Contact {
    std::size_t button;
    int row;
    int mask;
  };
  bool laser_;
  std::vector<Contact> contacts_;
  std::vector<emu::KeyboardRow> rows_;
  std::array<std::uint8_t, 8> keys_{};
  std::array<std::uint8_t, 4> pads_{};
  std::array<std::array<std::size_t, 6>, 2> sticks_{};
};

} // namespace vitrine::cores::crvision
