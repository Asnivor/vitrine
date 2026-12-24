// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/x16/smc.h"
#include "devices/rtc/mcp7940n/mcp7940n.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::x16 {

// The I2C bus on two pins of the first VIA, with the management controller and the clock chip on it. The 65C02 drives
// both lines bit by bit; the chips only ever pull the data line low.
class I2cBus {
public:
  I2cBus(Smc& smc, devices::Mcp7940n& clock) : smc_(smc), clock_(clock) {}

  void reset();
  // The lines as the 65C02 leaves them: true when it lets go.
  void set_lines(bool clock, bool data);
  // The data line as it is, with what the chips do to it.
  [[nodiscard]] bool data() const { return master_data_ && chip_data_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kAddress, kWrite, kRead };
  static constexpr int kBits = 8; // of a byte; the acknowledgement is the ninth

  void clock_rises();
  void clock_falls();
  // A whole byte has come in: true if somebody acknowledges it.
  [[nodiscard]] bool take_byte();
  void give_byte();

  Smc& smc_;
  devices::Mcp7940n& clock_;
  bool master_clock_ = true;
  bool master_data_ = true;
  bool chip_data_ = true;
  Phase phase_ = Phase::kIdle;
  int bit_ = 0;
  std::uint8_t shift_ = 0;
  std::uint8_t device_ = 0;
  bool reading_ = false; // what the address byte asked for
  bool refused_ = false; // the 65C02 wants no more bytes
};

} // namespace vitrine::cores::x16
