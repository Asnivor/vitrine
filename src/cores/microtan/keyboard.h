// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/bus/tanbus/keyboard/mt009.cpp (the key table and scan),
//   mt006.cpp (the hex keypad) and keyboard.cpp (the keyboard interface)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Microtan's two keyboards: the MT009 ASCII keyboard (a 9 x 8 matrix scanned by its own monitor
// EPROM, reporting a key through a strobe interrupt and a 7-bit ASCII latch) and the MT006 hex
// keypad (a 4 x 5 matrix of keys selected by four column lines written to &BFF2, with a strobe on
// bit 4). The core owns the interrupt flag; Keyboard supplies the scanned key and its state.

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::microtan {

enum class KeyboardKind : int { Mt009, Mt006 };

// One matrix position as the core adds it to the controller: the control's suffix (the button is
// "Key " + name) and where it sits in the keyboard's matrix (MT009: row 0-8, bit 0-7; MT006:
// column 0-3, bit 0-4).
struct MatrixKey {
  const char* name;
  std::uint8_t row;
  std::uint8_t bit;
};

[[nodiscard]] std::span<const MatrixKey> mt009_matrix_keys();
[[nodiscard]] std::span<const MatrixKey> mt006_matrix_keys();

// The on-screen layouts: the MT009's real rows (17 keys? no: 16, 13, 12, 12, 5 and the numeric
// keypad at the right) and the MT006's 4 x 5 grid.
[[nodiscard]] std::vector<emu::KeyboardRow> mt009_keyboard_rows();
[[nodiscard]] std::vector<emu::KeyboardRow> mt006_keyboard_rows();

// PC key bindings for both keyboards (the host ignores controls the current keyboard doesn't have).
[[nodiscard]] std::map<std::string, std::string> default_bindings();

class Keyboard {
public:
  explicit Keyboard(KeyboardKind kind) : kind_(kind) {}

  // Power-on clears the latched character and the modifiers; reset keeps the caps lock state but
  // starts a fresh scan (the MT009's controller is not reset by the CPU board, but its state is
  // deterministic either way).
  void reset(bool power);

  // MT009: row 0-8, bit 0-7 (the ALFA LOCK bit is driven by caps lock, not here).
  // MT006: column 0-3, bit 0-4.
  void set_matrix_key(int row, int bit, bool down);
  [[nodiscard]] bool caps_lock() const { return caps_lock_; }
  void set_caps_lock(bool on) { caps_lock_ = on; }

  // The 45 Hz MT009 scan. Returns true when it strobes a key (the core raises the keyboard IRQ).
  bool scan();

  // &BFF3's low seven bits.
  [[nodiscard]] std::uint8_t read() const;
  // &BFF2's write: the MT006's column latch (low nibble). The core takes bit 4 as the strobe level.
  void write(std::uint8_t value);

  [[nodiscard]] KeyboardKind kind() const { return kind_; }
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t row_value(int row) const;

  KeyboardKind kind_;
  // MT009.
  std::uint8_t kbd_ascii_ = 0;
  std::array<std::uint8_t, 9> previous_rows_{}; // the previous scan's rows (MAME's m_keyrows)
  std::array<std::uint8_t, 9> key_rows_{};      // physical keys, active high
  int last_row_ = 0, mask_ = 0, key_ = 0, repeat_ = 0, repeater_ = 0;
  bool caps_lock_ = true; // MAME's MT009 defaults the ALFA LOCK to on: commands are capitals
  // MT006.
  std::uint8_t column_ = 0;
  std::array<std::uint8_t, 4> keypad_rows_{};
};

} // namespace vitrine::cores::microtan
