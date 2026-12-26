// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::mbc55x {

std::vector<MatrixRow> keyboard_rows();

// The keyboard's own 8049, which scans its keys and sends their characters down one wire: a start bit, eight of data,
// a parity bit and two stop bits. Its program hasn't been read (the one dump is bad), so this does what the manual and
// MAME say that it does. A key pressed with CTRL comes with the wrong parity.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  void sample(const emu::InputFrame& input) { keys_.sample(input); }
  // One clock of the machine's serial chip, 78.67 kHz.
  void clock();
  // The wire, high when nothing is sent.
  [[nodiscard]] bool line() const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kLines = 12;

  void scan();
  void press(int line, int bit);
  void send_key();
  void send(int code, bool control);

  MatrixKeyboard keys_;
  std::array<std::uint8_t, kLines> down_{};
  bool capitals_ = false;
  bool cursor_keys_ = false; // NUM LOCK: the keypad moves the cursor
  bool graphics_ = false;
  int held_line_ = -1; // the key that repeats
  int held_bit_ = 0;
  int until_repeat_ = 0;
  std::uint16_t frame_ = 0; // the bits still to send, the next one lowest
  int bits_left_ = 0;
  int bit_clocks_ = 0;
  int scan_clocks_ = 0;
  int again_ = 0; // the 00 key's second 0
};

} // namespace vitrine::cores::mbc55x
