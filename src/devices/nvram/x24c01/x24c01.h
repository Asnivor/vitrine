// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Xicor's X24C01, 128 bytes of EEPROM on two wires. It is older than the I2C chips of its size: after the start there
// is no device's number, only the address and the direction in one byte. It is used as I2cEeprom is; the time that a
// byte takes to be stored isn't modelled.
class X24c01 {
public:
  static constexpr std::size_t kSize = 128;

  void update(bool clock, bool data);
  [[nodiscard]] bool data() const { return output_; }
  [[nodiscard]] std::span<std::uint8_t> contents() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Phase : std::uint8_t { kIdle, kAddress, kWrite, kRead };

  std::array<std::uint8_t, kSize> memory_{};
  std::uint8_t address_ = 0;
  std::uint8_t phase_ = kIdle;
  std::uint8_t shift_ = 0;
  std::uint8_t bits_ = 0; // of the byte, the ninth being the acknowledge
  bool clock_ = true;
  bool data_ = true;
  bool output_ = true;
};

} // namespace vitrine::devices
