// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Atmel's 24C family of EEPROMs on an I2C bus: the 24C02 (256 bytes, one byte of address) to the 24C256 (32K, two). The
// machine gives both lines in update() whenever it changes one; data() is the data line as the chip leaves it. The
// address pins are taken as tied low, and a byte is in the memory as soon as it is acknowledged: the chip's writing
// time of some milliseconds isn't modelled. See README.md.
class I2cEeprom {
public:
  // `size` is a power of two, in bytes; an empty chip reads FFh.
  explicit I2cEeprom(std::size_t size);

  void update(bool clock, bool data);
  [[nodiscard]] bool data() const { return output_; }

  [[nodiscard]] const std::vector<std::uint8_t>& contents() const { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  void set_contents(std::span<const std::uint8_t> bytes);

  void sync_state(emu::StateArchive& archive);

private:
  enum Phase : std::uint8_t { kIdle, kDevice, kAddressHigh, kAddressLow, kWrite, kRead };

  void clock_rises(bool data);
  void clock_falls();
  // The eighth bit is in: whether the chip acknowledges, and what follows.
  bool take_byte();
  void load_byte();

  std::vector<std::uint8_t> memory_;
  std::size_t page_; // a write goes round in it
  std::uint32_t address_ = 0;
  std::uint8_t phase_ = kIdle;
  std::uint8_t next_ = kIdle;
  std::uint8_t shift_ = 0;
  std::uint8_t bits_ = 0; // clocks of this byte so far, the acknowledge's the ninth
  bool clock_ = true;
  bool data_ = true;
  bool output_ = true;
  bool acknowledged_ = false; // by the machine, of a byte read
};

} // namespace vitrine::devices
