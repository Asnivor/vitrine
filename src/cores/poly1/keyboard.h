// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "devices/io/mc6821/mc6821.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::poly1 {

[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

// The Poly's keyboard: an encoder gives a code for the first key down, and a level for as long as it is held. The Poly
// 2's has other codes for the keys that aren't on a typewriter.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, bool second_model);

  // Once a frame: the code and the level go to the port.
  void sample(const emu::InputFrame& input, devices::Mc6821& port);
  // No key's code is out: the strobe is low, so that the first key makes an edge.
  void release(devices::Mc6821& port);
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  void sync_state(emu::StateArchive& archive);

private:
  struct Code {
    std::size_t key = 0;
    std::uint8_t plain = 0;
    std::uint8_t shifted = 0;
  };
  static constexpr int kNone = -1;

  MatrixKeyboard keys_;
  std::vector<Code> codes_;
  std::size_t shift_ = 0;
  std::size_t caps_lock_ = 0;
  bool caps_ = false;
  bool caps_held_ = false;
  int held_ = kNone; // the key in codes_ whose code is out
};

} // namespace vitrine::cores::poly1
