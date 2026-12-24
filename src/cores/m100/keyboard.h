// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::m100 {

// The 72 keys of the Model 100, the Tandy 102 and the Tandy 200, which are wired alike: nine lines of eight. CAPS LOCK
// and NUM stay down until they are pressed again.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  void release_locks();

  // The levels read back with some of the lines pulled low: a clear bit in `lines` for each, and in the result for each
  // key down on it.
  [[nodiscard]] std::uint8_t read(unsigned lines) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Lock {
    std::size_t key = 0;
    std::uint8_t contact = 0;
    bool held = false;
    bool down = false;
  };

  MatrixKeyboard keys_;
  Lock caps_;
  Lock num_;
};

} // namespace vitrine::cores::m100
