// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// National Semiconductor's INS8154: 128 bytes of RAM and two 8-bit ports, any bit of which can be an input or an
// output and can be set, cleared or read by itself (see README.md). The machine puts what is outside the chip on
// `port_a_in` and `port_b_in`, and reads the pins with `port_a()` and `port_b()`.
class Ins8154 {
public:
  static constexpr int kRamSize = 128;

  std::uint8_t port_a_in = 0xFF;
  std::uint8_t port_b_in = 0xFF;

  // The NRST pin: both ports become inputs, their output latches and the mode are cleared. The RAM stays.
  void reset();

  // The I/O half (M/IO low), by the low seven address bits.
  [[nodiscard]] std::uint8_t read(int address) const;
  void write(int address, std::uint8_t value);

  // The RAM half (M/IO high).
  [[nodiscard]] std::uint8_t read_ram(int address) const { return ram_[static_cast<std::size_t>(address & 0x7F)]; }
  void write_ram(int address, std::uint8_t value) { ram_[static_cast<std::size_t>(address & 0x7F)] = value; }
  void fill_ram(std::uint8_t value) { ram_.fill(value); }

  // The pins: the latch where a bit is an output, what the machine drives where it is an input.
  [[nodiscard]] std::uint8_t port_a() const { return pins(latch_a_, direction_a_, port_a_in); }
  [[nodiscard]] std::uint8_t port_b() const { return pins(latch_b_, direction_b_, port_b_in); }

  void sync_state(emu::StateArchive& ar);

private:
  // The register addresses: 0x00-0x1F work on one bit (bits 0-2 the bit, bit 3 the port, bit 4 set or clear).
  static constexpr int kSetBit = 0x10;
  static constexpr int kPortB = 0x08;
  static constexpr int kPortA = 0x20;
  static constexpr int kPortBAll = 0x21;
  static constexpr int kDirectionA = 0x22;
  static constexpr int kDirectionB = 0x23;
  static constexpr int kMode = 0x24;

  [[nodiscard]] static std::uint8_t pins(std::uint8_t latch, std::uint8_t direction, std::uint8_t in) {
    return static_cast<std::uint8_t>((latch & direction) | (in & ~direction));
  }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint8_t latch_a_ = 0;
  std::uint8_t latch_b_ = 0;
  std::uint8_t direction_a_ = 0;  // 1: an output
  std::uint8_t direction_b_ = 0;
  std::uint8_t mode_ = 0;
};

} // namespace vitrine::devices
