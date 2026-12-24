// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Intersil IM6402 UART (also Harris's HD-6402): no registers, only pins, which its machines put on ports. A character
// at a time (Intersil, IM6402/IM6403 data sheet). Time is its clock, sixteen to a bit; what arrives comes when the other
// end says, through receive().
class Im6402 {
public:
  void reset();
  void run_to(std::int64_t clock);

  // CRL: the levels of SBS, EPE, PI, CLS1 and CLS2, from bit 0.
  void write_control(std::uint8_t value) { control_ = value & 0x1F; }
  void write_data(std::uint8_t value);
  // Reads RBR and clears DR, as machines wire them together.
  std::uint8_t read_data();

  // TBRE: the transmit buffer is empty.
  [[nodiscard]] bool buffer_empty() const { return !waiting_; }
  // DR: a character is waiting to be read.
  [[nodiscard]] bool data_ready() const { return received_; }
  // OE: one came before the last was read.
  [[nodiscard]] bool overrun() const { return overrun_; }

  // A character has arrived.
  void receive(std::uint8_t value);
  // One that has been sent since this was last called, or -1.
  int take_sent();
  // The clocks one character takes, its start and stop bits included.
  [[nodiscard]] int character_clocks() const;

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint8_t data_mask() const;
  void start_sending();

  std::uint8_t control_ = 0x1F;
  std::uint8_t receive_data_ = 0;
  std::uint8_t waiting_data_ = 0;
  std::uint8_t sending_ = 0;
  int sent_ = -1;
  bool received_ = false;
  bool overrun_ = false;
  bool waiting_ = false;
  std::int64_t clock_ = 0;
  std::int64_t send_end_ = INT64_MAX;
};

} // namespace vitrine::devices
