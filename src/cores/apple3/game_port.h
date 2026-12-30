// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::apple3 {

// The two joysticks. A converter measures one line at a time: a capacitor charges while the program waits, and a ramp
// then takes the time to empty that the line's voltage gives it.
class GamePort {
public:
  explicit GamePort(emu::ControllerDefinition& controller);

  void reset();
  void sample(const emu::InputFrame& input);
  // A cycle of the 1 MHz clock.
  void tick();

  // C058 to C05F: the line chosen, and the ramp.
  void control(unsigned port);
  // C060 to C063: a button, in bit 7.
  [[nodiscard]] std::uint8_t button(unsigned number) const;
  // C066: still counting.
  [[nodiscard]] bool busy() const { return ramping_; }

  void sync_state(emu::StateArchive& archive);
  static void add_bindings(std::map<std::string, std::string>& bindings);

private:
  static constexpr std::size_t kPlayers = 2;
  static constexpr std::size_t kDirections = 4;
  static constexpr std::size_t kButtons = 2;

  [[nodiscard]] int chosen_line() const;

  std::array<std::array<std::size_t, 2>, kPlayers> axes_{};
  std::array<std::array<std::size_t, kDirections>, kPlayers> directions_{};
  std::array<std::array<std::size_t, kButtons>, kPlayers> buttons_{};

  std::array<int, 2 * kPlayers> positions_{};       // P1's X and Y, P2's X and Y
  std::array<bool, kPlayers * kButtons> pressed_{}; // P1's two, P2's two
  std::uint8_t line_ = 0;
  int charge_ = 0;
  int phase_ = 0; // of the converter's clock against the machine's
  bool charging_ = false;
  bool ramping_ = false;
};

} // namespace vitrine::cores::apple3
