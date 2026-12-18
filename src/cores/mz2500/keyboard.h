// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::cores::mz2500 {

// The MZ-2500's keyboard matrix: fourteen active-low rows of eight contacts, read through the Z80 PIO's
// port A select latch (PIO PA0-3 pick the row, PA4 low or all ones reads every row for the key-down
// status). The matrix and the PIO's decode are MAME's mz2500.cpp input ports and pio_porta_r.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);
  void sample(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t read(int select) const;
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  static std::map<std::string, std::string> bindings();
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kRows = 14;
  std::array<int, kRows * 8> buttons_{};
  std::array<std::uint8_t, 16> rows_{};
};

} // namespace vitrine::cores::mz2500
