// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Sergey Svishchev
// Derived from: MAME @ db241df3f0 src/devices/machine/ie15_kbd.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::dvk {

// The 15ВВВ-97-006, the keyboard of the 15IE terminal: four rows of 24 contacts and a PROM that turns a contact, the
// shift and the alphabet that the terminal has chosen into a character's code.
class Ie15Keyboard {
public:
  explicit Ie15Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame. `latin`: the terminal's choice.
  void sample(const emu::InputFrame& input, bool latin);
  // The next key for the terminal (Ie15Terminal::receive_key), or -1.
  int next();
  // "SetUp", which stays down until it is pressed again.
  [[nodiscard]] bool setup() const { return setup_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRows = 4;
  static constexpr std::size_t kQueue = 16;

  void send(std::uint16_t key);

  MatrixKeyboard matrix_;
  std::array<std::uint32_t, kRows> down_{};
  std::array<std::uint16_t, kQueue> queue_{};
  std::uint8_t queued_ = 0;
  std::int32_t held_ = -1;   // the contact that repeats: its row times 32 and its column, or -1
  std::uint16_t held_key_ = 0; // and what it sent
  int held_frames_ = 0;
  bool setup_down_ = false;
  bool setup_ = false;
};

} // namespace vitrine::cores::dvk
