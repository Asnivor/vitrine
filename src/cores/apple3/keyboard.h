// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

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

namespace vitrine::cores::apple3 {

// The keyboard and its encoder, which gives a code for each key and its shifts and repeats a key that is held. A
// letter's code is the capital's: the machine reads the shift keys and ALPHA LOCK for itself.
class Keyboard {
public:
  // The III Plus has the Apple IIe's keys, with DELETE.
  Keyboard(emu::ControllerDefinition& controller, bool plus);

  void power_on();
  // True when the encoder has a new code, or the same one again.
  bool sample(const emu::InputFrame& input);

  // C000 to C007: the code, and in bit 7 whether it is new. C010 forgets that.
  [[nodiscard]] std::uint8_t data() const;
  void clear_strobe() { strobe_ = false; }
  // C008 to C00F: the shift keys, low when down but for SHIFT.
  [[nodiscard]] std::uint8_t modifiers() const;

  [[nodiscard]] bool reset_down() const { return matrix_.pressed(reset_); }
  [[nodiscard]] bool control_down() const { return matrix_.pressed(control_); }

  void sync_state(emu::StateArchive& archive);
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kLines = 16;

  MatrixKeyboard matrix_;
  std::size_t shift_;
  std::size_t control_;
  std::size_t lock_;
  std::size_t open_apple_;
  std::size_t solid_apple_;
  std::size_t reset_;
  std::array<std::uint32_t, kLines> held_{};
  std::uint8_t code_ = 0;
  bool strobe_ = false;
  bool locked_ = true; // ALPHA LOCK is down
  bool lock_held_ = false;
  int repeat_ = 0; // frames until the key held is given again, or 0
};

} // namespace vitrine::cores::apple3
