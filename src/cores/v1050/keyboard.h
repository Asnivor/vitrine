// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/visual/v1050.cpp and v1050kb.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::v1050 {

// The keyboard, which has a processor of its own whose ROM isn't dumped: it sends a byte for a key, with the shift,
// control and lock keys worked into it already.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame.
  void sample(const emu::InputFrame& input);
  // The next byte to send, or -1.
  int take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static const std::vector<MatrixRow>& rows();

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int code_of(std::size_t key) const;
  void send(std::uint8_t code);

  MatrixKeyboard keys_;
  std::size_t left_shift_;
  std::size_t right_shift_;
  std::size_t control_;
  std::array<std::uint32_t, 16> held_{};
  bool capitals_ = false;
  bool numbers_ = false;
  std::array<std::uint8_t, 16> waiting_{};
  std::int32_t count_ = 0;
};

} // namespace vitrine::cores::v1050
