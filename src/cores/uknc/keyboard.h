// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468 emulator/emubase/Board.cpp and Memory.cpp (how the keys are scanned)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "cores/uknc/channels.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::uknc {

// The keyboard: a counter goes over the matrix, a place each line of the picture, and stops where a key went down, or
// at a row whose last key came up, until the processor has read it.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  // The next place.
  void scan(VectorRequests& requests);

  [[nodiscard]] std::uint16_t status() const { return status_; } // 177700
  void write_status(std::uint16_t value, VectorRequests& requests);
  [[nodiscard]] std::uint16_t peek_data() const { return data_; }
  std::uint16_t read_data(VectorRequests& requests); // 177702

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRows = 16;

  void found(VectorRequests& requests);

  MatrixKeyboard matrix_;
  std::uint8_t place_ = 0; // bits 0-3 the row, 4-6 the column, 7 set while looking for rows let go
  std::uint16_t status_ = 0;
  std::uint16_t data_ = 0;
  std::array<bool, kRows> down_{}; // rows with a key that was reported
};

} // namespace vitrine::cores::uknc
