// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The CDP1871 keyboard encoder: it drives eleven lines in turn, looks at eight contacts on each, and stops at the first
// key it finds down. DATA AVAILABLE then says there is a code to read, and REPEAT follows it while the key stays down;
// when it is let go the scan goes on. SHIFT and CONTROL are latched when the key is found, ALPHA is looked at as the
// code is read.
//
// One step of the scan takes one clock, the CPU's TPB in the machines here, so a key is found within 88 machine cycles.
//
// Source: RCA's CDP1871 datasheet; its table of codes as MAME's cdp1871.cpp has it (BSD-3-Clause, Curt Coder), as
// behaviour. Of two keys on one line MAME sees neither; here the scan stops at the first, as the chip's own sense does.
class Cdp1871 {
public:
  static constexpr int kLines = 11;
  static constexpr int kContacts = 8;

  void set_shift(bool down) { shift_ = down; }
  void set_control(bool down) { control_ = down; }
  void set_alpha(bool on) { alpha_ = on; }

  // One clock. `lines` has a set bit for each key down.
  void clock(const std::array<std::uint8_t, kLines>& lines) {
    data_available_ = next_available_;
    repeat_ = next_repeat_;
    if (!found_ && ++contact_ == kContacts) {
      contact_ = 0;
      line_ = (line_ + 1) % kLines;
    }
    if (((lines[static_cast<std::size_t>(line_)] >> contact_) & 1) == 0) {
      found_ = false;
      next_repeat_ = false;
    } else if (found_) {
      next_repeat_ = true;
    } else {
      found_ = true;
      shift_latch_ = shift_;
      control_latch_ = control_;
      next_available_ = true;
    }
  }

  [[nodiscard]] bool data_available() const { return data_available_; }
  [[nodiscard]] bool repeat() const { return repeat_; }

  [[nodiscard]] std::uint8_t peek() const { return code(line_, contact_, shift_latch_, control_latch_, alpha_); }
  std::uint8_t read() {
    next_available_ = false; // at the next TPB
    return peek();
  }

  // The code of a key.
  [[nodiscard]] static std::uint8_t code(int line, int contact, bool shift, bool control, bool alpha) {
    constexpr std::array<std::uint8_t, kContacts> kSpecial = {0x20, 0xFF, 0x0A, 0x1B, 0xFF, 0x0D, 0xFF, 0x7F};
    constexpr int kSpecialLine = 6;
    if (line == kSpecialLine) {
      return kSpecial[static_cast<std::size_t>(contact)];
    }
    if (line > kSpecialLine) {
      return static_cast<std::uint8_t>(0x80 + (line - kSpecialLine - 1) * kContacts + contact);
    }
    const int position = line * kContacts + contact;
    if (line < 2) {
      // figures; the last four of them have their shifts the other way round
      const int plain = position < 12 ? 0x30 + position : 0x20 + position;
      return static_cast<std::uint8_t>(control ? 0xFF : shift ? plain ^ 0x10 : plain);
    }
    const int letter = position - 2 * kContacts; // 0 for @, 1 to 26 for the letters, 27 to 31 for the signs after them
    if (control) {
      return static_cast<std::uint8_t>(letter);
    }
    const bool is_letter = letter >= 1 && letter <= 26;
    const bool lower = is_letter ? !shift && !alpha : shift;
    return static_cast<std::uint8_t>((lower ? 0x60 : 0x40) + letter);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1871", 1, [&] {
      archive.sync("line", line_);
      archive.sync("contact", contact_);
      archive.sync("found", found_);
      archive.sync("shift", shift_);
      archive.sync("control", control_);
      archive.sync("alpha", alpha_);
      archive.sync("shift_latch", shift_latch_);
      archive.sync("control_latch", control_latch_);
      archive.sync("data_available", data_available_);
      archive.sync("next_available", next_available_);
      archive.sync("repeat", repeat_);
      archive.sync("next_repeat", next_repeat_);
    });
  }

private:
  int line_ = 0;
  int contact_ = 0;
  bool found_ = false;
  bool shift_ = false;
  bool control_ = false;
  bool alpha_ = false;
  bool shift_latch_ = false;
  bool control_latch_ = false;
  bool data_available_ = false;
  bool next_available_ = false;
  bool repeat_ = false;
  bool next_repeat_ = false;
};

} // namespace vitrine::devices
