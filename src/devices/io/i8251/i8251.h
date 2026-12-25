// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Intel's 8251A serial chip in its asynchronous mode, a character at a time (Intel, 8251A data sheet). Time is its
// transmit clock, TxC; what arrives comes when the other end says, through receive().
class I8251 {
public:
  // Status register bits.
  static constexpr int kTransmitReady = 0x01;
  static constexpr int kReceiveReady = 0x02;
  static constexpr int kTransmitEmpty = 0x04;
  static constexpr int kParityError = 0x08;
  static constexpr int kOverrun = 0x10;
  static constexpr int kFramingError = 0x20;
  static constexpr int kDataSetReady = 0x80;
  // Command register bits.
  static constexpr int kTransmitEnable = 0x01;
  static constexpr int kDataTerminalReady = 0x02;
  static constexpr int kReceiveEnable = 0x04;
  static constexpr int kSendBreak = 0x08;
  static constexpr int kErrorReset = 0x10;
  static constexpr int kRequestToSend = 0x20;
  static constexpr int kInternalReset = 0x40;

  void reset();
  void run_to(std::int64_t clock);
  // When a character will have been sent, or INT64_MAX.
  [[nodiscard]] std::int64_t next_event() const { return send_end_; }

  [[nodiscard]] std::uint8_t status() const;
  std::uint8_t read_data();
  void write_control(std::uint8_t value);
  void write_data(std::uint8_t value);

  // A character has arrived; `framing_error` says that its stop bit was low.
  void receive(std::uint8_t value, bool framing_error = false);
  // Or, for a line whose characters may be cut short or spoilt: the RxD pin at one clock of RxC. The chip finds the
  // start bit and checks the parity and the stop bit.
  void receive_clock(bool line);
  // One that has been sent since this was last called, or -1.
  int take_sent();

  [[nodiscard]] bool receive_ready() const { return received_; }
  // The TxRDY pin, which the transmitter must be enabled for.
  [[nodiscard]] bool transmit_ready() const { return !waiting_ && (command_ & kTransmitEnable) != 0; }
  [[nodiscard]] bool transmit_empty() const { return !waiting_ && send_end_ == INT64_MAX; }
  // The TxD pin in the clock that is running: high unless a character's 0 or a break is on it.
  [[nodiscard]] bool transmit_line() const;
  [[nodiscard]] int command() const { return command_; }
  // The mode instruction: the clocks of a bit, the length of a character, its parity and stop bits.
  [[nodiscard]] int mode() const { return mode_; }
  // What the mode says of a character, for a machine that has the line's bits: clocks to a bit, data bits, and whether
  // a parity bit follows them.
  [[nodiscard]] int clocks_per_bit() const { return (mode_ & 3) == 3 ? 64 : (mode_ & 3) == 2 ? 16 : 1; }
  [[nodiscard]] int data_bits() const { return 5 + (mode_ >> 2 & 3); }
  [[nodiscard]] bool parity() const { return (mode_ & 0x10) != 0; }
  void set_data_set_ready(bool on) { data_set_ready_ = on; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Expecting : std::uint8_t { Mode, FirstSync, SecondSync, Command };

  void start_sending();
  // The stop bits may be one and a half.
  [[nodiscard]] int character_half_bits() const;
  [[nodiscard]] int character_clocks() const { return character_half_bits() * clocks_per_bit() / 2; }

  Expecting expecting_ = Expecting::Mode;
  int mode_ = 0;
  int command_ = 0;
  int errors_ = 0;
  std::uint8_t receive_data_ = 0;
  std::uint8_t waiting_data_ = 0;
  std::uint8_t sending_ = 0;
  int sent_ = -1;
  bool received_ = false;
  bool waiting_ = false;
  bool data_set_ready_ = false;
  int receive_clocks_ = -1; // since the start bit's edge, or -1 between characters
  int receive_shift_ = 0;   // the character's bits so far, and its parity's
  std::int64_t clock_ = 0;
  std::int64_t send_end_ = INT64_MAX;
};

} // namespace vitrine::devices
