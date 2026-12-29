// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8042/at_keyboard.h"
#include "devices/io/mc6850/mc6850.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::ql {

// The Thor's keyboard socket: a PC AT's keyboard on a 6850, whose clocks are the keyboard's own. RTS holds them low, so
// that a program can push the start bit out by hand; a low data line with a high clock then asks the keyboard to clock
// the rest of the byte in. CTS is the clock line, inverted.
class KeyboardLine {
public:
  devices::AtKeyboard keyboard{devices::AtKeyboard::Model::kEnhanced};

  void power_on();
  // `cycles` of the processor's 7.5 MHz.
  void advance(int cycles) {
    phase_ += cycles;
    while (phase_ >= kHalfClock) {
      phase_ -= kHalfClock;
      half_clock();
    }
  }

  [[nodiscard]] std::uint8_t peek(int reg) const { return acia_.peek(reg); }
  std::uint8_t read(int reg) { return acia_.read(reg); }
  void write(int reg, std::uint8_t value);
  [[nodiscard]] bool interrupt() const { return acia_.irq(); }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { kIdle, kSend, kReceive };
  static constexpr int kHalfClockMicroseconds = 40; // the keyboard clocks its line at 12.5 kHz
  static constexpr int kHalfClock = kHalfClockMicroseconds * 15 / 2;

  void half_clock();
  void set_clock(bool high);
  void look_at_acia_clock();
  [[nodiscard]] bool acia_holds_clock() const;

  devices::Mc6850 acia_;
  std::int32_t phase_ = 0;
  Mode mode_ = Mode::kIdle;
  bool clock_ = true;
  bool acia_clock_ = true;
  bool transmit_line_ = true;  // the 6850's TXD
  bool keyboard_line_ = true;  // the data line as the keyboard drives it
  std::int32_t bits_ = 0;      // still to go in the keyboard's transfer
  std::uint32_t shift_ = 0;    // the keyboard's
  std::int32_t rest_ = 0;      // half clocks before its next transfer
  std::uint32_t transmit_ = 0; // the 6850's shift register, and its bits still to go
  std::int32_t transmit_bits_ = 0;
};

} // namespace vitrine::cores::ql
