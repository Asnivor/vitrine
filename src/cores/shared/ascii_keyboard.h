// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores {

// A keyboard that sends ASCII, as sold with the bare boards of the 1970s: an encoder with a strobe, which the
// computer's port holds until the program reads it. Its keys are a MatrixKeyboard's, on four lines from `first_line`
// on, each at the line and bit of its unshifted code, so a machine can put it beside keys of its own.
//
// The layout is the usual one of these encoders, in which a shift changes one bit: ! over 1, " over 2, and so on. Its
// alpha lock is down, so letters are capitals, with the shift or without.
class AsciiKeyboard {
public:
  static constexpr int kLines = 4;

  [[nodiscard]] static std::vector<MatrixRow> rows(int first_line);

  AsciiKeyboard(const MatrixKeyboard& keys, int first_line);

  // Once a frame, after the keys were sampled.
  void sample();
  void reset();

  // A key has been pressed since the last read.
  [[nodiscard]] bool ready() const { return ready_; }
  [[nodiscard]] std::uint8_t peek() const { return code_; }
  [[nodiscard]] std::uint8_t read() {
    ready_ = false;
    return code_;
  }

  void sync_state(emu::StateArchive& archive);

private:
  const MatrixKeyboard& keys_;
  std::size_t first_line_;
  std::size_t shift_;
  std::size_t control_;
  std::array<std::uint32_t, kLines> held_{};
  std::uint8_t code_ = 0;
  bool ready_ = false;
};

} // namespace vitrine::cores
