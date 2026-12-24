// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::trs80m2 {

// The Model II's keyboard: a box of its own whose microcontroller sends a character for each key pressed. SHIFT, CTRL,
// CAPS, LOCK and REPEAT stay inside it.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // Once a frame: the keys pressed since the last wait to be sent.
  void sample(const emu::InputFrame& input);
  // The next character to send.
  [[nodiscard]] bool waiting() const { return count_ > 0; }
  std::uint8_t take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] std::vector<std::string> lit_keys() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  struct Code {
    std::size_t key = 0; // in keys_
    std::uint8_t plain = 0;
    std::uint8_t shifted = 0;
    std::uint8_t control = 0;
  };

  void send(const Code& code);

  MatrixKeyboard keys_;
  std::vector<Code> codes_;
  std::size_t shift_ = 0;
  std::size_t control_ = 0;
  std::size_t caps_ = 0;
  std::size_t lock_ = 0;
  std::size_t repeat_ = 0;

  std::vector<std::uint8_t> down_; // one for each of codes_
  bool caps_down_ = false;
  bool lock_down_ = false;
  bool caps_on_ = false;
  bool lock_on_ = false;
  int last_ = -1; // the last key pressed, which REPEAT repeats while it is held
  int repeat_wait_ = 0;
  std::array<std::uint8_t, 8> queue_{};
  int count_ = 0;
};

} // namespace vitrine::cores::trs80m2
