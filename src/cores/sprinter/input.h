// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/sprinter.cpp (the Spectrum's keys on a PC's keyboard, the joypads' phases)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::sprinter {

// The Spectrum's 40 keys, as the logic makes them of the PC keyboard's.
class SpectrumKeys {
public:
  static constexpr std::uint8_t kCaps = 1;
  static constexpr std::uint8_t kSymbol = 2;
  // A key of the PC's and the Spectrum's that it presses: a row, a column and the shifts that go down with it.
  struct Key {
    const char* name;
    std::uint8_t row;
    std::uint8_t column;
    std::uint8_t shifts = 0;
  };

  // Once the PC's keys are among the controls. The keys are the Sprinter's if no others are given.
  explicit SpectrumKeys(const emu::ControllerDefinition& controller);
  SpectrumKeys(const emu::ControllerDefinition& controller, std::span<const Key> keys);
  void sample(const emu::InputFrame& input);
  // The five keys of each half row whose address line is low, as port &FE has them.
  [[nodiscard]] std::uint8_t read(std::uint8_t lines) const;

private:
  struct Contact {
    std::size_t button;
    std::uint8_t row;
    std::uint8_t bit;
    std::uint8_t shifts;
  };
  std::vector<Contact> contacts_;
  std::array<std::uint8_t, 8> rows_{}; // bits set are keys down; sampled anew each frame
};

// A Sega joypad with up to eight buttons. A line that the machine moves picks which of them its six wires carry.
class Joypad {
public:
  Joypad(emu::ControllerDefinition& controller, int player);
  void sample(const emu::InputFrame& input);
  void select(bool level) {
    if (level != ((phase_ & 1) != 0)) {
      phase_ = (phase_ + 1) & 0xFF;
    }
  }
  void restart() { phase_ = 0; } // at each of the picture's interrupts
  [[nodiscard]] std::uint8_t read() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kButtons = 12;
  std::array<std::size_t, kButtons> buttons_{};
  std::uint16_t down_ = 0;
  std::uint8_t phase_ = 0;
};

// The serial mouse again as a Kempston mouse, which the Spectrum's programs know: two counters and the buttons.
class KempstonMouse {
public:
  // Once the mouse is among the controls.
  explicit KempstonMouse(const emu::ControllerDefinition& controller);
  void sample(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t read(std::uint8_t high) const;
  void sync_state(emu::StateArchive& archive);

private:
  std::size_t left_;
  std::size_t right_;
  std::size_t axis_x_;
  std::size_t axis_y_;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t buttons_ = 0xFF;
};

} // namespace vitrine::cores::sprinter
