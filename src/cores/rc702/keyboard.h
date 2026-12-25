// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::rc702 {

// The keyboard: its own processor turns a key into a character, which it puts on eight lines with a strobe.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame, which is 20 ms.
  void sample(const emu::InputFrame& input);
  // The next character, or -1.
  int take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static const std::vector<MatrixRow>& rows();

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int code_of(std::size_t key) const;
  void send(int code);

  MatrixKeyboard keys_;
  std::size_t shift_;
  std::size_t control_;
  std::array<std::uint32_t, 16> held_{};
  bool capitals_ = false;
  std::int32_t repeating_ = -1; // the key that was pressed last
  std::int32_t wait_ms_ = 0;    // until it is sent again
  std::array<std::uint8_t, 8> waiting_{};
  std::int32_t count_ = 0;
};

} // namespace vitrine::cores::rc702
