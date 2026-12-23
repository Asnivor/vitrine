// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::abc80 {

// The ABC 80's keyboard, which gives the machine a key's ASCII code (in Sweden's version of the set) with a strobe that
// stays up while the key is down. The machine repeats a held key by itself.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // The keys of this frame, which begins at `now`; `gap` is how long the strobe drops between two keys.
  void sample(const emu::InputFrame& input, std::int64_t now, std::int64_t gap);
  // Lets the strobe rise when it is due. True if it just did.
  bool raise_strobe(std::int64_t now);

  // What the PIO's port A sees: the code in bits 0 to 6 and the strobe in bit 7.
  [[nodiscard]] std::uint8_t port() const { return static_cast<std::uint8_t>(code_ | (strobe_ ? 0x80 : 0)); }
  [[nodiscard]] bool upper_case() const { return upper_case_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kNone = -1;

  [[nodiscard]] int newest_key() const;
  [[nodiscard]] std::uint8_t code_of(int address) const;

  MatrixKeyboard matrix_;
  std::size_t upper_case_key_;
  std::size_t control_key_;
  std::size_t shift_key_;
  std::vector<std::uint32_t> before_; // the matrix a frame ago
  int key_ = kNone;                   // the key whose code is sent
  std::uint8_t code_ = 0;
  bool strobe_ = false;
  bool waiting_ = false; // a key is down and its strobe not up yet
  std::int64_t strobe_at_ = 0;
  bool upper_case_ = true;
  bool upper_case_held_ = false;
};

} // namespace vitrine::cores::abc80
