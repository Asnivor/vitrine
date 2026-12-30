// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/mame/philips/odyssey2.cpp (the keys' matrix)
// Modifications: Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::odyssey2 {

// The keyboards: a flat one of 48 keys, that of the Videopac+ with its codes for the Home Computer Module, and the
// Odyssey 3's.
enum class Keys : std::uint8_t { Flat, Plus, Odyssey3 };

inline constexpr std::size_t kKeyLines = 8;
inline constexpr const char* kResetKey = "Key Reset";

[[nodiscard]] std::vector<MatrixRow> key_rows(Keys keys);
[[nodiscard]] std::map<std::string, std::string> default_controls();

// The two sticks. Which of them a game for one player listens to is each game's own affair, so the first player's can
// move both until somebody touches the second's.
class Sticks {
public:
  explicit Sticks(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input, bool shared);
  void power_on() { joined_ = false; }
  // The lines that a stick pulls low: up, right, down, left and the button.
  [[nodiscard]] std::uint8_t closed(std::size_t socket) const { return closed_[socket]; }

  void sync_state(emu::StateArchive& archive);

  static constexpr std::size_t kPlayers = 2;

private:
  static constexpr std::size_t kContacts = 5;
  std::array<std::array<std::size_t, kContacts>, kPlayers> buttons_{};
  std::array<std::uint8_t, kPlayers> closed_{};
  bool joined_ = false; // the second player has
};

} // namespace vitrine::cores::odyssey2
