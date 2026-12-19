// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::kc85 {

// The KC 85 keyboard: 63 key contacts in the U807's 8 by 8 matrix (scan code = line * 8 + bit, the
// last slot unused) plus the shift key wired to the chip's mode pin. The chip sends impulses 1.024 ms
// apart; the time between two impulses carries one bit: 5 ticks for a 0, 7 for a 1. A word is an
// impulse, the shift state, the six scan-code bits least significant first, then a long gap.
//
// The control names are the keys' own legends, from the CAOS key translation table (the same table
// in CAOS 2.2, 3.x and 4.x): one legend for the unshifted key and the shifted one as `alt`.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  // The PC keyboard bindings for the machine's controls.
  static std::map<std::string, std::string> bindings();
  // The keyboard in the machine's rows, for the on-screen keyboard.
  static std::vector<emu::KeyboardRow> layout();

  // Samples the controller into the matrix for the frame.
  void sample(const emu::InputFrame& input);
  void reset();

  // One tick of the 976.6 Hz keyboard clock (1.024 ms): returns the level driven on the keyboard
  // line during this tick (one tick wide impulses, the time between them carrying the bits).
  bool tick();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kKeyCount = 64;

  struct Pending {
    int code = 0;
    bool shift = false;
  };

  [[nodiscard]] bool build_word();
  void scan();

  std::array<int, kKeyCount> buttons_{};
  int shift_button_ = -1;
  std::array<std::uint8_t, 8> lines_{};
  bool shift_ = false;
  std::array<Pending, kKeyCount> queue_{};
  int queue_head_ = 0;
  int queue_count_ = 0;
  // The U807: one tick wide impulses, 5 ticks apart for a 0 bit, 7 for a 1, and 14 ticks between
  // the words of a key.
  std::array<int, 8> gaps_{};
  int gap_index_ = 0;
  int countdown_ = 0;
  bool active_ = false;
  int idle_ticks_ = 0;
};

} // namespace vitrine::cores::kc85
