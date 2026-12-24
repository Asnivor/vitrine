// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::acornsys {

// ---- the System 1's keypad ----

// A key of the keypad: a column (0-7, the digit being lit) and a row (0-2: port A's bits 3 to 5), or RST.
struct PadKey {
  static constexpr int kReset = -1;
  const char* control;
  const char* legend;  // as printed above the key
  int column;          // kReset: the reset key
  int row;
  int panel_column;    // where it is on the panel: 0-5 across, 0 (RST) to 4 down
  int panel_row;
};

[[nodiscard]] std::span<const PadKey> pad_keys();
[[nodiscard]] std::vector<emu::KeyboardRow> pad_layout();

// ---- the ASCII keyboard of the Systems 2 to 5 ----

enum class KeyKind : std::uint8_t { Character, Shift, ShiftLock, Control, CapsLock, Repeat, Blank, Break };

struct Key {
  const char* control;
  KeyKind kind;
  std::uint8_t plain;    // the ASCII code
  std::uint8_t shifted;  // and with SHIFT
};

[[nodiscard]] std::span<const Key> keys();
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

[[nodiscard]] std::map<std::string, std::string> bindings();

// The encoder (an AY-3-4592) and the logic round it, as the CPU's port sees them: the ASCII code of the last key
// pressed on bits 0 to 6, and on bit 7 a strobe that is low while a key is held. After half a second, or at once with
// REPEAT, the strobe goes up and down again by itself.
class Keyboard {
public:
  explicit Keyboard(std::int64_t cpu_hz) : cpu_hz_(cpu_hz) {}

  // The keys held in this frame, one flag for each of keys().
  void set_keys(std::span<const bool> held, std::int64_t now);
  [[nodiscard]] std::uint8_t read(std::int64_t now) const;
  [[nodiscard]] bool blank() const { return blank_; }
  [[nodiscard]] bool caps_lock() const { return caps_lock_; }
  [[nodiscard]] bool shift_lock() const { return shift_lock_; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::size_t kMaxKeys = 72;

  std::int64_t cpu_hz_;
  std::array<bool, kMaxKeys> held_{};
  bool caps_lock_ = true;  // a key that stays down: taken to be down, as DOS wants its commands in capitals
  bool shift_lock_ = false;
  bool blank_ = false;
  bool any_ = false;       // a character's key is down
  bool repeat_ = false;    // REPEAT is down
  std::uint8_t code_ = 0;
  std::int64_t since_ = 0;         // when the key went down
  std::int64_t repeat_since_ = 0;  // when REPEAT did
};

} // namespace vitrine::cores::acornsys
