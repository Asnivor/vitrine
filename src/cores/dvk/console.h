// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::dvk {

// The processor board's serial line to its terminal (a 1801VP1-065), with DEC's KL11 registers:
// +0 the receiver's status, +2 its data, +4 the sender's status, +6 its data.
class Console {
public:
  static constexpr std::uint16_t kEnable = 0000100; // the interrupt
  static constexpr std::uint16_t kReady = 0000200;
  static constexpr std::uint16_t kOverrun = 0010000;

  // How long a character takes on the line, in the machine's clocks.
  explicit Console(std::int64_t character_time) : character_time_(character_time) {}

  void reset();
  // True when the character being sent has gone, which `sent` then has.
  bool catch_up(std::int64_t now, std::uint8_t& sent);
  void receive(std::uint8_t value);

  [[nodiscard]] std::uint16_t peek(int offset) const;
  std::uint16_t read(int offset);
  void write(int offset, std::uint16_t value, std::int64_t now);

  [[nodiscard]] bool receiver_interrupt() const { return receiver_interrupt_; }
  [[nodiscard]] bool sender_interrupt() const { return sender_interrupt_; }
  void take_receiver_interrupt() { receiver_interrupt_ = false; }
  void take_sender_interrupt() { sender_interrupt_ = false; }

  void sync_state(emu::StateArchive& archive);

private:
  static void enable(std::uint16_t& status, bool& interrupt, std::uint16_t value);

  const std::int64_t character_time_;
  std::uint16_t receiver_ = 0;
  std::uint16_t sender_ = kReady;
  std::uint8_t received_ = 0;
  std::uint8_t sending_ = 0;
  bool receiver_interrupt_ = false;
  bool sender_interrupt_ = false;
  std::int64_t sent_at_ = -1; // when the character will have gone, or -1
};

} // namespace vitrine::cores::dvk
