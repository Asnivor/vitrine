// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// A chip on an I2C bus with a set of byte registers (README.md): after its address, the first byte written picks a
// register, and those after it go to that one and on; a read goes on from there. What the registers do is the
// machine's.
class I2cRegisters {
public:
  static constexpr std::size_t kMost = 256;

  // `address`: the seven-bit one.
  explicit I2cRegisters(std::uint8_t address) : address_(address) {}

  void power_on() {
    lines_ = {};
    phase_ = Phase::kIdle;
    drives_low_ = false;
  }

  // The two lines as they now are, open-collector: high unless somebody holds them.
  void set_lines(bool clock, bool data);
  // True while the chip holds the data line.
  [[nodiscard]] bool drives_low() const { return drives_low_; }

  [[nodiscard]] std::uint8_t get(std::size_t index) const { return registers_[index]; }
  void set(std::size_t index, std::uint8_t value) { registers_[index] = value; }
  // The registers that can't be written keep what set() gave them.
  void set_fixed(std::size_t index, std::uint8_t value) {
    registers_[index] = value;
    fixed_[index] = true;
  }
  // Counts the bytes written, so that the machine sees when there are new ones.
  [[nodiscard]] std::uint32_t writes() const { return writes_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kAddress, kRegister, kWrite, kRead, kIgnore };
  struct Lines {
    bool clock = true;
    bool data = true;
  };

  void byte_received();

  std::uint8_t address_;
  std::array<std::uint8_t, kMost> registers_{};
  std::array<bool, kMost> fixed_{};
  Lines lines_;
  Phase phase_ = Phase::kIdle;
  bool drives_low_ = false;
  std::uint8_t shift_ = 0;
  std::uint8_t bits_ = 0; // of a byte; at 8 it is the acknowledgement's turn
  std::uint8_t pointer_ = 0;
  std::uint32_t writes_ = 0;
};

} // namespace vitrine::devices
