// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::z1013 {

// The keyboards the machine was used with. Each hangs on the same socket: the column latch at port 8 (four bits) and
// the PIO's B0-B3 for the rows, B4 out.
enum class KeyboardKind {
  Membrane,  // the board's own: 8 columns of 4 keys, four of them shifts for the other characters
  Matrix8x8, // the A.2 monitor's typewriter keyboard: 8 columns of 8 keys, B4 choosing the half
  // R. Brosig's: a scrapped office keyboard behind a 1-of-16 decoder, the row as a number on B0-B3
  K7659,
  K7652,
  K7669,
  S6009,
};

[[nodiscard]] KeyboardKind keyboard_kind(std::string_view id);
[[nodiscard]] const char* keyboard_shape(KeyboardKind kind);

class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // Port 8 written.
  void select(std::uint8_t value);
  // The rows on the PIO's B0-B3 (a key pulls its line low), with B4 as the machine drives it.
  [[nodiscard]] std::uint8_t rows(bool upper_half) const;

  // Brosig's keyboards have a key click (its speaker on the reset line of the two lamps) and two lamps.
  [[nodiscard]] bool click() const { return column_ == kResetLamps && has_decoder(); }
  [[nodiscard]] std::vector<std::string> lit_keys() const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] KeyboardKind kind() const { return kind_; }
  // The default keys of every keyboard together: the names a keyboard doesn't have are not used.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kModifierColumn = 7;
  static constexpr std::uint8_t kSetHardcopyLamp = 12;
  static constexpr std::uint8_t kSetShiftLockLamp = 13;
  static constexpr std::uint8_t kResetLamps = 14;
  static constexpr std::uint8_t kAllColumns = 15;

  [[nodiscard]] bool has_decoder() const { return kind_ >= KeyboardKind::K7659; }
  [[nodiscard]] std::uint8_t encoded_rows() const;

  KeyboardKind kind_;
  MatrixKeyboard matrix_;
  std::uint8_t column_ = 0;
  bool shift_lock_lamp_ = false;
  bool hardcopy_lamp_ = false;
};

} // namespace vitrine::cores::z1013
