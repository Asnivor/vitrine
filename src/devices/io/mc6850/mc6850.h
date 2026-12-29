// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06, mc6850.c, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Motorola MC6850 ACIA: the BBC Micro's cassette and RS423 serial port. The receiver takes bits
// (start, 7 or 8 data, parity, stop) from whatever drives it (the BBC's Serial ULA decodes them from the
// tape), latches the byte and raises RDRF; DCD's rising edge is latched and can interrupt; CTS high
// inhibits TDRE. With the clock divider at /64 the receiver takes one bit in four (300 baud on a 1200
// baud bit stream, as the BBC's tape does it). beebjit's model, measured on BBCs (the Frak tape's master
// reset; DCD unlatched by a data read).
class Mc6850 {
public:
  Mc6850() { power_on(); }

  void power_on();

  [[nodiscard]] std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int reg) const { return (reg & 1) == 0 ? status_for_read_ : receive_; }

  // ---- the lines ----
  void receive_bit(bool bit);
  void set_dcd(bool on);
  void set_cts(bool on);
  [[nodiscard]] bool irq() const { return (status_ & kIrq) != 0; }
  [[nodiscard]] bool rts() const;
  // The byte written to the transmitter, taken (TDRE set again); the BBC's tape has nothing to record it.
  [[nodiscard]] bool transmit_ready() const { return (status_ & kTdre) == 0; }
  // The control register: the counter divide (bits 0-1: /1, /16, /64) and the word (bits 2-4: data bits,
  // parity and stop bits), for whoever shifts the transmitter's bits out (the BBC's tape recording).
  [[nodiscard]] std::uint8_t control() const { return control_; }
  std::uint8_t transmit();

  void sync_state(emu::StateArchive& ar);

private:
  enum : std::uint8_t { kRdrf = 0x01, kTdre = 0x02, kDcd = 0x04, kCts = 0x08, kFe = 0x10, kOvrn = 0x20, kPe = 0x40,
                        kIrq = 0x80 };
  enum : int { kNeedStart = 1, kNeedData = 2, kNeedParity = 3, kNeedStop = 4 };

  void reset();
  void update();
  void clear_receive_state();
  bool deliver(std::uint8_t byte);

  std::uint8_t status_for_read_ = 0, status_ = 0, control_ = 0, receive_ = 0, transmit_ = 0;
  int state_ = kNeedStart;
  std::uint8_t sr_ = 0;
  int sr_count_ = 0;
  bool parity_ = false;
  int divide_counter_ = 0;
  bool sr_parity_error_ = false, sr_framing_error_ = false, sr_overflow_ = false;
  bool dcd_ = false;
};

} // namespace vitrine::devices
