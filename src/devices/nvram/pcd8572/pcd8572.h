// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/PCD8572.cpp, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The Philips PCD8572: 128 bytes of EEPROM on an I2C bus, the BBC Master Compact's settings (where the
// Master 128 has its CMOS RAM). The machine drives the clock and data lines and calls update() when they
// change; data_output() is the line as the chip leaves it (it pulls it low to acknowledge, and drives
// it while sending). As b2 models it: a START (data falling while the clock is high) begins a transfer,
// a STOP (data rising) ends it; the slave address (&A0, its low bit the direction), a word address, then
// bytes written or read in turn, each acknowledged, the address stepping on (wrapping at 128).
class Pcd8572 {
public:
  static constexpr int kSize = 128;

  void update(bool clock, bool data);
  [[nodiscard]] bool data_output() const { return data_output_; }

  [[nodiscard]] const std::array<std::uint8_t, kSize>& contents() const { return ram_; }
  void set_contents(std::span<const std::uint8_t> data);

  void sync_state(emu::StateArchive& ar);

private:
  enum State : int { kIdle, kStartReceiveSlaveAddress, kReceiveSlaveAddress, kReceiveWordAddress,
                     kSendAcknowledge, kReceiveData, kSendData, kReceiveAcknowledge };

  bool received_value(bool clock, bool data);
  void send_acknowledge(int next) {
    state_ = kSendAcknowledge;
    next_state_ = next;
  }

  std::array<std::uint8_t, kSize> ram_{};
  bool old_clock_ = false, old_data_ = false;
  std::uint8_t value_ = 0, value_mask_ = 0;
  bool data_output_ = true;
  bool bit_sent_ = false;  // a bit is on the line (sending): its clock's falling edge moves to the next
  std::uint8_t address_ = 0;
  int state_ = kIdle, next_state_ = kIdle;
};

} // namespace vitrine::devices
