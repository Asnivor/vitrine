// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/ds6417.{h,cpp}, copyright-holders Carl

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Dallas Semiconductor's DS6417: a card of 32K with a battery, on a clock, a data line and a reset.
class Ds6417 {
public:
  static constexpr std::size_t kBytes = 0x8000;

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint8_t> memory() const { return memory_; }

  // RST: low ends a command.
  void set_reset(bool level);
  void set_data(bool level) { data_ = level; }
  void set_clock(bool level);
  [[nodiscard]] bool data() const { return data_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Command : std::uint8_t {
    kReadCrc = 0x03,
    kReadProtection = 0x05,
    kRead = 0x06,
    kWriteProtection = 0x0E,
    kWrite = 0x11,
    kReadMasked = 0x18
  };

  void restart();
  void shift_out();
  void shift_in();
  void take_command_byte();
  void start();
  void add_to_crc(bool bit);

  std::array<std::uint8_t, kBytes> memory_{};
  bool reset_ = false;
  bool clock_ = false;
  bool data_ = false;
  bool reading_ = false;
  bool started_ = false; // the command is in
  std::uint8_t command_ = 0;
  std::uint32_t address_ = 0;
  std::uint16_t protection_ = 0;
  std::uint8_t crc_ = 0;
  std::uint8_t shifter_ = 0;
  std::uint32_t count_ = 0; // bits
};

} // namespace vitrine::devices
