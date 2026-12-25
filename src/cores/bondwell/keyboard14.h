// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::bondwell {

// The Bondwell 12's and 14's keyboard: an AY-5-3600 finds the keys and sends a number of nine bits for each, one bit at
// a time.
class Keyboard14 {
public:
  [[nodiscard]] static const std::vector<MatrixRow>& rows();
  [[nodiscard]] static std::map<std::string, std::string> bindings() { return MatrixKeyboard::bindings(rows()); }

  explicit Keyboard14(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame. True: a key has been found, and its first bit is on the line.
  bool sample(const emu::InputFrame& input);
  // The line for the next bit.
  void next_bit() { sent_ = sent_ < kBits ? sent_ + 1 : kBits; }
  [[nodiscard]] bool line() const {
    return sent_ < kBits && (code_ >> kOrder[static_cast<std::size_t>(sent_)] & 1) != 0;
  }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kBits = 9;
  // The board's shift register has them in this order.
  static constexpr std::array<int, kBits> kOrder = {6, 3, 1, 0, 2, 4, 5, 7, 8};

  MatrixKeyboard keys_;
  std::size_t shift_;
  std::size_t control_;
  std::array<std::uint32_t, 9> held_{}; // the keys already sent, on each line
  std::int32_t code_ = 0;
  std::int32_t sent_ = kBits;
};

} // namespace vitrine::cores::bondwell
