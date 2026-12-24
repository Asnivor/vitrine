// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::falcon030 {

// The two enhanced joystick ports, each with a Jaguar pad: nine buttons and a keypad, read four at a time by the
// rows that the program pulls low (Hatari joy.c, Joy_StePadButtons_DIPSwitches_ReadWord and Joy_StePadMulti_ReadWord).
class Pads {
public:
  explicit Pads(emu::ControllerDefinition& controller);
  void reset() { rows_ = 0xff; }
  void update(const emu::InputFrame& input);

  void select(std::uint8_t rows) { rows_ = rows; } // FF9203
  [[nodiscard]] std::uint8_t buttons() const;      // FF9201
  [[nodiscard]] std::uint8_t directions() const;   // FF9202

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPorts = 2;
  static constexpr std::size_t kButtons = 9;
  static constexpr std::size_t kKeys = 12;

  // Which row of a port is low: the first of them, or -1.
  [[nodiscard]] int row(std::size_t port) const;

  std::array<std::array<std::size_t, kButtons + kKeys>, kPorts> controls_{};
  std::array<std::uint32_t, kPorts> pressed_{}; // a bit for each of the controls
  std::uint8_t rows_ = 0xff;
};

} // namespace vitrine::cores::falcon030
