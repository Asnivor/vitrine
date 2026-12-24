// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <limits>
#include <vector>

namespace vitrine::devices {

// Texas Instruments' TMS9902 asynchronous communications controller: a UART and an interval timer on 32 bits of the
// TMS9900's serial I/O bus (CRU). Vitrine's own, written from TI's data manual.
//
// Time is the chip's clock, an absolute count that only goes forward: advance() before touching it. The serial lines
// are followed bit by bit, so a modem can be wired to them. CTS is tied to RTS, as machines without a modem do.
class Tms9902 {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  void reset();
  void advance(std::int64_t now);
  // The next time at which the chip does something by itself.
  [[nodiscard]] std::int64_t next_event() const;

  // The 32 bits, from 0.
  void write(int bit, bool level);
  [[nodiscard]] bool read(int bit) const;

  void set_input(bool level) { input_ = level; }
  void set_data_set_ready(bool on);
  [[nodiscard]] bool output() const { return output_; }
  [[nodiscard]] bool request_to_send() const { return rts_; } // true when active
  [[nodiscard]] bool interrupt() const;
  // The characters sent since the last call, for a printer that needs no line.
  [[nodiscard]] std::vector<std::uint8_t> take_sent();

  void sync_state(emu::StateArchive& archive);

private:
  // The registers that bits 0 to 10 write, in the order they are chosen, and the enables above them.
  static constexpr std::uint32_t kTransmitRate = 1u << 11;
  static constexpr std::uint32_t kReceiveRate = 1u << 12;
  static constexpr std::uint32_t kInterval = 1u << 13;
  static constexpr std::uint32_t kControl = 1u << 14;
  static constexpr std::uint32_t kLoadFlags = kTransmitRate | kReceiveRate | kInterval | kControl;
  static constexpr std::uint32_t kRequest = 1u << 16;
  static constexpr std::uint32_t kBreak = 1u << 17;
  static constexpr std::uint32_t kReceiveEnable = 1u << 18;
  static constexpr std::uint32_t kTransmitEnable = 1u << 19;
  static constexpr std::uint32_t kTimerEnable = 1u << 20;
  static constexpr std::uint32_t kDataSetEnable = 1u << 21;
  static constexpr int kIdle = -1;

  void write_data(int bit, bool level);
  [[nodiscard]] int divider() const { return (control_ & 0x08) != 0 ? 4 : 3; }
  [[nodiscard]] int data_bits() const { return 5 + (control_ & 3); }
  [[nodiscard]] bool parity() const { return (control_ & 0x20) != 0; }
  [[nodiscard]] int half_bit(std::uint16_t rate) const;
  void start_timer();
  void update_transmitter();
  void next_sent_bit();
  void next_received_bit();
  void character_received(bool stop_bit);

  std::int64_t now_ = 0;
  std::uint32_t flags_ = 0; // bits 11 to 21 as written
  std::uint8_t control_ = 0;
  std::uint8_t interval_ = 0;
  std::uint16_t transmit_rate_ = 0;
  std::uint16_t receive_rate_ = 0;

  std::int64_t timer_at_ = kNever;
  bool timer_elapsed_ = false;
  bool timer_error_ = false;

  std::uint8_t buffer_ = 0;
  bool buffer_empty_ = true;
  bool rts_ = false;
  bool output_ = true;
  std::uint32_t sending_ = 0; // the bits left of the character, the next at the bottom
  int sending_bits_ = 0;
  std::int64_t send_at_ = kNever; // when the bit in hand ends

  bool input_ = true;
  int receiving_ = kIdle;
  std::int64_t receive_at_ = kNever;
  std::uint16_t received_bits_ = 0;
  std::uint8_t received_ = 0;
  bool received_loaded_ = false;
  bool overrun_ = false;
  bool parity_error_ = false;
  bool framing_error_ = false;

  bool data_set_ready_ = false;
  bool data_set_changed_ = false;
  std::vector<std::uint8_t> sent_;
};

} // namespace vitrine::devices
