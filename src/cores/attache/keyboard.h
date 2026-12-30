// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/skeleton/attache.cpp (BSD-3-Clause, copyright-holders Barry Rodewald)

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::attache {

// The keyboard: it tells the computer of a key on its one data line, and then shifts the key's number out on it, a bit
// at each pulse of a clock that the program makes.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame.
  void sample(const emu::InputFrame& input);

  void set_clock(bool high);
  // The data line: high for "a key waits" and, while its number is read, for each 0 in it.
  [[nodiscard]] bool line() const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static const std::vector<MatrixRow>& rows();

  void sync_state(emu::StateArchive& archive);

private:
  MatrixKeyboard keys_;
  std::size_t shift_;
  std::size_t control_;
  std::int32_t key_ = -1; // the one that is down, or -1
  std::int32_t scan_ = 0; // where the search for the next goes on
  std::int32_t count_ = 0;
  std::uint8_t code_ = 0;
  bool waiting_ = false; // there is a key that hasn't been read to its end
  bool clock_ = true;
  std::int32_t position_ = 0; // 0: "a key waits"; 1 to 8: the number's bits, the lowest first
};

} // namespace vitrine::cores::attache
