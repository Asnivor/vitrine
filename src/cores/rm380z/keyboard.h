// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::cores::rm380z {

// The keys. A key's place in the matrix is the ASCII code it sends without SHIFT: line = its high four bits.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

// The 380Z's keyboard has an encoder of its own: it sends the ASCII code of a key as it goes down, and again while REPT
// is held with it.
class AsciiKeyboard {
public:
  // Once a frame: the code sent, if any.
  std::optional<std::uint8_t> sample(const MatrixKeyboard& keys);

  [[nodiscard]] bool caps_lock() const { return caps_lock_; }
  void power_on() { *this = {}; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCodeLines = 8;

  std::uint16_t held_[kCodeLines]{};
  std::uint8_t last_code_ = 0; // of the key that went down last
  int repeat_ = 0;             // frames until REPT sends it again
  bool caps_held_ = false;
  bool caps_lock_ = true;
};

} // namespace vitrine::cores::rm380z
