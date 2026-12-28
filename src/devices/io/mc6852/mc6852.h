// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/mc6852.cpp and mc6852.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Motorola's MC6852 Synchronous Serial Data Adapter: three bytes of queue each way between a processor's bus and a
// line of bits with a clock of its own. The transmitter is all here for words of eight bits without parity; the
// receiver finds one sync character. See README.md for what isn't.
class Mc6852 {
public:
  void reset();

  // `data`: the register select line. Low is the status and control register 1, high the one it chooses.
  [[nodiscard]] std::uint8_t read(bool data);
  void write(bool data, std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const;

  // One period of the transmitter's clock: the bit now on the line.
  bool clock_transmitter();
  // A bit off the line, with the receiver's clock.
  void clock_receiver(bool bit);

  [[nodiscard]] bool interrupt() const { return (status() & kInterrupt) != 0; }
  // The SM/DTR pin, true when high.
  [[nodiscard]] bool terminal_ready_pin() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kReceived = 0x01;
  static constexpr std::uint8_t kRoom = 0x02;
  static constexpr std::uint8_t kUnderflow = 0x10;
  static constexpr std::uint8_t kOverrun = 0x20;
  static constexpr std::uint8_t kInterrupt = 0x80;

  struct Queue {
    std::array<std::uint8_t, 3> bytes{};
    std::uint8_t count = 0;

    [[nodiscard]] bool full() const { return count == bytes.size(); }
    void put(std::uint8_t value);
    std::uint8_t take();
  };

  // How many bytes it takes, or how much room, before the status says so.
  [[nodiscard]] int threshold() const;
  void receive(std::uint8_t value);

  std::array<std::uint8_t, 3> control_{};
  std::uint8_t sync_code_ = 0;
  Queue transmit_;
  Queue receive_;
  std::uint8_t errors_ = 0; // the underflow and the overrun
  std::uint8_t transmit_shift_ = 0xFF;
  std::uint8_t transmit_bits_ = 0; // left to send
  std::uint8_t receive_shift_ = 0;
  std::uint8_t receive_bits_ = 0;
  bool in_sync_ = false;
};

} // namespace vitrine::devices
