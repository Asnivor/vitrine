// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::fm11 {

[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

// The FM-11's keyboard, which has a processor of its own and sends a code of 16 bits for each key: a character in the
// low byte, or 01 in the high one for a function or cursor key. BREAK has a wire of its own too. The keys are looked at
// once a frame, and wait here until the machine takes them.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // The keyboard says that it is there, before any key.
  void introduce();
  // True: BREAK has just been pressed.
  [[nodiscard]] bool sample(const emu::InputFrame& input);

  [[nodiscard]] bool ready() const { return waiting_ > 0; }
  // The next code; call it when there is one.
  int take();

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] std::vector<std::string> lit_keys() const;

  void sync_state(emu::StateArchive& archive);

private:
  void send(int code);
  [[nodiscard]] int code_of(std::size_t key) const;

  MatrixKeyboard keys_;
  std::size_t break_;
  std::size_t left_shift_;
  std::size_t right_shift_;
  std::size_t control_;
  std::size_t graph_;
  std::size_t caps_;
  std::size_t kana_;
  std::vector<std::size_t> typed_; // each coded key's number in keys_
  std::vector<std::uint8_t> held_; // of the same

  std::array<std::uint16_t, 16> queue_{};
  int waiting_ = 0;
  int repeated_ = -1; // the key that repeats
  int repeat_wait_ = 0;
  bool caps_on_ = false;
  bool kana_on_ = false;
  bool caps_held_ = false;
  bool kana_held_ = false;
  bool break_held_ = false;
};

} // namespace vitrine::cores::fm11
