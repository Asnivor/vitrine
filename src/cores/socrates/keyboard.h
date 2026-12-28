// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/socrates.cpp (the codes, what the receiver's chip does),
// copyright-holders Jonathan Gevaryahu

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::socrates {

[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();
[[nodiscard]] std::map<std::string, std::string> keyboard_bindings();

// The keyboard, which sends by infrared light, with a pad at either end; the mouse; and the console's chip that
// receives them. That chip keeps up to eight codes of twelve bits. Its program was never read out, so it is written
// from what the console sees.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  void reset(); // the chip
  void power_on();
  // Once in kTickCycles of the processor's.
  static constexpr int kTickCycles = 3000;
  void tick();

  // The code that the console holds: the high eight bits, or the low four with the mark that it is one.
  [[nodiscard]] std::uint8_t read(bool low) const {
    return static_cast<std::uint8_t>(low ? taken_ & 0xFF : taken_ >> 8);
  }
  void ask_for_next() {
    asked_ = true;
    taken_ = kNothing;
  }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint16_t kNothing = 0x0001;
  static constexpr std::uint16_t kRepeated = 0x1000;

  [[nodiscard]] std::uint16_t code() const; // of what is held, 0 for nothing
  void queue(std::uint16_t code);

  MatrixKeyboard matrix_;
  std::array<std::size_t, 10> pads_{};
  std::size_t shift_;
  std::array<std::size_t, 2> mouse_buttons_{};
  std::array<std::size_t, 2> mouse_axes_{};
  std::uint16_t held_pads_ = 0;
  std::uint8_t held_buttons_ = 0;
  std::array<std::int32_t, 2> moved_{}; // across and down, what isn't sent yet

  std::array<std::uint16_t, 8> queue_{};
  std::uint8_t first_ = 0;
  std::uint8_t count_ = 0;
  std::uint16_t taken_ = kNothing;
  bool asked_ = true;
  std::uint16_t last_code_ = 0;
  std::int32_t wait_ = 0; // until the held key counts again, in ticks
  std::uint8_t last_buttons_ = 0;
};

} // namespace vitrine::cores::socrates
