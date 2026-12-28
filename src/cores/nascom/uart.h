// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Paul Danials
// Derived from: MAME @ db241df3f0 src/mame/nascom/nascom1.cpp (the HD-6402/AY-31015 pin use and status bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::nascom {

// The AY-3-1015 / HD-6402 universal asynchronous receiver/transmitter the Nascoms use for the
// cassette interface. The Nascoms strap it for eight data bits, no parity and one stop bit, so only
// that framing is modelled; its receiver and transmitter clocks are the 16x baud clocks the core
// drives from the cassette's baud rate. Data is sent and received least significant bit first.
//
// The Nascom 1 runs it at 3906.25 Hz (244 baud) and the Nascom 2 at 19230.77 Hz (1200 baud) or a
// quarter of that (300 baud). `clock()` advances both the transmitter and receiver by one 16x clock:
// the caller calls it once for each rising edge of RCP/TCP.
class Ay31015 {
 public:
  Ay31015() { reset(); }

  void reset();

  // A write to the transmitter buffer. Ignored while the buffer is still full, as the hardware's
  // TBMT flag tells software to wait before writing another byte.
  void transmit(std::uint8_t value);
  // A read of the receiver buffer; clears DAV and the receiver's error flags (the Nascoms strap
  // auto-RDAV, as MAME's AY31015 does).
  std::uint8_t receive();

  // One 16x clock edge of both the transmitter and the receiver.
  void clock();

  // The serial input (SI pin, true for a mark).
  void set_si(bool level) { si_ = level; }
  // The serial output (SO pin, true for a mark; the idle line is a mark).
  [[nodiscard]] bool so() const { return tx_out_; }

  // The Nascom's status byte (port 2): bits 0, 4 and 5 read as one; bit 1 overrun, bit 2 parity,
  // bit 3 framing, bit 6 transmitter buffer empty (TBMT), bit 7 data available (DAV). MAME's
  // nascom1_port_02_r gives the same layout.
  [[nodiscard]] std::uint8_t status() const;

  [[nodiscard]] bool tx_buffer_empty() const { return !tx_buffer_full_; }
  [[nodiscard]] bool data_available() const { return rx_data_ready_; }
  [[nodiscard]] bool overrun() const { return overrun_; }
  [[nodiscard]] bool framing_error() const { return framing_error_; }

  void sync_state(emu::StateArchive& archive);

 private:
  // transmitter
  std::uint8_t tx_buffer_ = 0;
  bool tx_buffer_full_ = false;
  std::uint8_t tx_shift_ = 0;
  bool tx_active_ = false;
  int tx_bit_ = 0;  // 0 start, 1..8 data, 9 stop
  int tx_div_ = 0;
  bool tx_out_ = true;

  // receiver
  enum class RxState { Idle, Start, Data, Stop };
  RxState rx_state_ = RxState::Idle;
  bool si_ = true;
  int rx_div_ = 0;
  int rx_bit_ = 0;
  std::uint8_t rx_shift_ = 0;
  std::uint8_t rx_data_ = 0;
  bool rx_data_ready_ = false;
  bool overrun_ = false;
  bool parity_error_ = false;
  bool framing_error_ = false;
};

} // namespace vitrine::cores::nascom
