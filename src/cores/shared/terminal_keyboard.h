// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores {

// A terminal's keyboard, or one sold with a board of the late 1970s: it sends ASCII, in small letters too, and a key
// that is held repeats. (ascii_keyboard.h is the older kind, with capitals only.)
class TerminalKeyboard {
public:
  // The arrow keys, whose codes are the terminal's to choose.
  enum Arrow : std::uint8_t { kUp = 0x80, kDown, kRight, kLeft };

  [[nodiscard]] static const std::vector<MatrixRow>& rows();
  [[nodiscard]] static std::map<std::string, std::string> bindings() { return MatrixKeyboard::bindings(rows()); }

  explicit TerminalKeyboard(emu::ControllerDefinition& controller);

  // Once a frame: the character that the keys send in it, if any.
  std::optional<std::uint8_t> sample(const emu::InputFrame& input);
  void reset(bool caps_lock = false);

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }

  void sync_state(emu::StateArchive& archive);

private:
  struct Key {
    std::size_t index = 0;
    std::uint8_t plain = 0;
    std::uint8_t shifted = 0;
    bool letter = false;
  };
  [[nodiscard]] std::uint8_t code(const Key& key) const;

  MatrixKeyboard keys_;
  std::vector<Key> characters_;
  std::vector<std::uint8_t> held_; // of characters_, as they were in the last frame
  std::size_t shift_;
  std::size_t control_;
  std::size_t caps_lock_;
  bool caps_ = false;
  bool caps_held_ = false;
  std::int32_t repeating_ = -1; // the key pressed last, while it is down
  std::int32_t frames_ = 0;     // until it repeats
};

} // namespace vitrine::cores
