// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Fabio Priuli
// Derived from: MAME @ db241df3f0 src/devices/bus/intv_ctrl/handctrl.cpp, ecs_ctrl.cpp (the codes, and the keyboards'
// matrix) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::intellivision {

// What is in the Entertainment Computer System's sockets.
enum class Extra : std::uint8_t { None, Keyboard, Controllers, Synthesizer };

// The keys of the hand controllers, and of a keyboard.
[[nodiscard]] std::vector<MatrixRow> key_rows(Extra extra);
[[nodiscard]] std::map<std::string, std::string> default_controls();

// A hand controller: twelve keys, three action buttons at its sides (the upper two are one), and a disc of sixteen
// directions. All of them share eight lines.
class HandControllers {
public:
  static constexpr std::size_t kMost = 4;

  HandControllers(emu::ControllerDefinition& controller, std::size_t count);

  void sample(const emu::InputFrame& input, const MatrixKeyboard& keys);
  // The lines, low where a contact is closed.
  [[nodiscard]] std::uint8_t lines(std::size_t player) const { return lines_[player]; }

  // The disc's direction, from 0 up and clockwise, for a push of so much to the right and down.
  static constexpr int kDirections = 16;
  [[nodiscard]] static int direction(std::int32_t right, std::int32_t down);

private:
  static constexpr std::int32_t kEdge = 100;
  struct Disc {
    std::size_t up = 0;
    std::size_t down = 0;
    std::size_t left = 0;
    std::size_t right = 0;
    std::size_t across = 0;
    std::size_t along = 0;
  };
  std::vector<Disc> discs_;
  std::array<std::uint8_t, kMost> lines_{0xFF, 0xFF, 0xFF, 0xFF};
};

// What the computer reads on its second port's side for the lines pulled low on the first.
[[nodiscard]] std::uint8_t keyboard_lines(const MatrixKeyboard& keys, std::uint8_t selected);

} // namespace vitrine::cores::intellivision
