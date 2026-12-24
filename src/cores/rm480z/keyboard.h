// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::rm480z {

[[nodiscard]] std::vector<MatrixRow> keyboard_rows();
inline constexpr const char* kCapsLock = "Key Caps Lock"; // a key that stays down

// The 480Z's keyboard looks at one of its 64 keys at a time. When it finds one that has gone down or come up it sends
// its number, and waits until the machine has taken it.
class KeyScanner {
public:
  static constexpr int kLines = 8;

  void sample(const MatrixKeyboard& keys, bool caps_lock);

  // The next key. True: it has changed, and the strobe goes to the timers.
  bool step();
  [[nodiscard]] bool scanning() const { return !held_ && !waiting_; }
  [[nodiscard]] bool waiting() const { return waiting_; }
  std::uint8_t take();
  // The line from the machine: the scanner forgets the keys and stops.
  void hold(bool on);

  void reset() { *this = {}; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kReleased = 0x80;
  static constexpr int kKeys = 64;

  std::array<std::uint8_t, kLines> down_{};
  std::array<std::uint8_t, kLines> seen_{};
  int place_ = 0;
  std::uint8_t code_ = 0;
  bool waiting_ = false;
  bool held_ = true;
};

} // namespace vitrine::cores::rm480z
