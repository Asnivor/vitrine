// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::radio86rk {

// The Radio-86RK family keyboard matrices and on-screen layouts. The matrix wiring follows MAME's
// radio86.cpp (Radio-86RK, and Apogey BK-01 which shares it) and mikrosha.cpp input ports: eight
// lines of eight contacts read through the 8255 (port A selecting the line on the Radio-86RK, port B
// on the Mikrosha), and the three modifiers on the 8255's port C (bits 5-7; the bit assignments
// differ between the two machines). The keys are named by their Latin legends (the Cyrillic JCUKEN
// legends are printed on the on-screen keys too).
class Keyboard {
public:
  enum class Layout { Radio86, Mikrosha };

  explicit Keyboard(emu::ControllerDefinition& controller, Layout layout);

  void sample(const emu::InputFrame& input);
  // The AND of the selected lines, active low: 0xFF with no key down.
  [[nodiscard]] std::uint8_t read(std::uint8_t mask) const;
  // Port C's pins: the modifiers (active low) and the tape input in bit 4 (high when the tape is
  // stopped or its signal is at the high level).
  [[nodiscard]] std::uint8_t port_c_pins(bool tape_high) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  struct Contact {
    const char* control;
    int line;
    int bit;
  };
  struct KeyButton {
    int button = -1;
    int line = -1;
    int bit = 0;
  };

  Layout layout_;
  std::vector<KeyButton> keys_;
  int shift_button_ = -1;
  int ctrl_button_ = -1;
  int ruslat_button_ = -1;
  std::array<std::uint8_t, 8> lines_{};
  bool shift_ = false;
  bool ctrl_ = false;
  bool ruslat_ = false;
};

} // namespace vitrine::cores::radio86rk
