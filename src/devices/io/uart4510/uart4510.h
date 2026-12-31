// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The serial port inside the CSG 4510, written from the "C64DX System Specification" (Commodore, 1991), section 2.3.6:
// a transmitter with one byte of room behind it, a receiver, a sixteen-bit divider and two interrupts, each of which
// can go to IRQ or to NMI.
//
// Asynchronous characters only. The synchronous modes and the wait for ten marks (IDLE) are registers and no more.
class Uart4510 {
public:
  void reset();
  // One period of the 7.16 MHz (7.09 MHz) clock, or several.
  void clock(int periods);

  // Registers 0 to 6: data, status, control, divider low and high, interrupt mask, interrupt flags.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);

  [[nodiscard]] bool irq() const { return (mask_ & 0xC0) != 0 && (flags() & mask_ & 0xC0) != 0; }
  [[nodiscard]] bool nmi() const { return (mask_ & 0x30) != 0 && (flags() & mask_ & 0x30) != 0; }

  [[nodiscard]] bool txd() const { return txd_; }
  void set_rxd(bool level) { rxd_ = level; }

  void sync_state(emu::StateArchive& ar);

private:
  static constexpr std::uint8_t kFull = 0x01, kOverrun = 0x02, kParityError = 0x04, kFrameError = 0x08, kIdle = 0x10,
                                kEndOfTransmission = 0x20, kEmpty = 0x40, kDone = 0x80;
  static constexpr std::uint8_t kEvenParity = 0x01, kParity = 0x02, kReceiverOn = 0x40, kTransmitterOn = 0x80;

  [[nodiscard]] int data_bits() const { return 8 - (control_ >> 2 & 3); }
  [[nodiscard]] std::uint8_t flags() const;
  [[nodiscard]] bool parity_of(std::uint8_t value) const;
  void subinterval();
  void transmit();
  void receive();

  std::uint8_t status_ = 0, control_ = 0, mask_ = 0;
  std::uint16_t divider_ = 0;
  std::int32_t count_ = 0;  // to the next sixteenth of a bit

  std::uint8_t waiting_ = 0, received_ = 0;
  bool waiting_full_ = false;
  std::uint16_t transmit_bits_ = 0;
  std::uint8_t transmit_left_ = 0, transmit_phase_ = 0;
  std::uint16_t receive_bits_ = 0;
  std::uint8_t receive_count_ = 0, receive_phase_ = 0;
  bool receiving_ = false;
  bool txd_ = true, rxd_ = true, rxd_before_ = true;
};

} // namespace vitrine::devices
