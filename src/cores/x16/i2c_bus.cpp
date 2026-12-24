// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x16/i2c_bus.h"

namespace vitrine::cores::x16 {

void I2cBus::reset() {
  master_clock_ = true;
  master_data_ = true;
  chip_data_ = true;
  phase_ = Phase::kIdle;
  bit_ = 0;
}

void I2cBus::set_lines(bool clock, bool data) {
  if (clock == master_clock_ && data == master_data_) {
    return;
  }
  const bool before = this->data();
  const bool clock_before = master_clock_;
  master_clock_ = clock;
  master_data_ = data;
  if (clock && clock_before) {
    // The data line moves only while the clock is low, but for these two marks
    if (before && !this->data()) {
      phase_ = Phase::kAddress;
      bit_ = 0;
      chip_data_ = true;
    } else if (!before && this->data()) {
      phase_ = Phase::kIdle;
      chip_data_ = true;
    }
  } else if (clock) {
    clock_rises();
  } else if (clock_before) {
    clock_falls();
  }
}

void I2cBus::clock_rises() {
  if (phase_ == Phase::kRead) {
    if (bit_ > kBits) {
      refused_ = data();
    }
  } else if (phase_ != Phase::kIdle && bit_ < kBits) {
    shift_ = static_cast<std::uint8_t>((shift_ << 1) | (data() ? 1 : 0));
    ++bit_;
  }
}

void I2cBus::clock_falls() {
  switch (phase_) {
  case Phase::kIdle:
    break;
  case Phase::kAddress:
  case Phase::kWrite:
    if (bit_ == kBits) {
      chip_data_ = !take_byte();
      ++bit_;
      if (chip_data_) {
        phase_ = Phase::kIdle; // nobody's
      }
    } else if (bit_ > kBits) {
      chip_data_ = true;
      bit_ = 0;
      phase_ = reading_ ? Phase::kRead : Phase::kWrite;
      if (reading_) {
        give_byte();
      }
    }
    break;
  case Phase::kRead:
    if (bit_ < kBits) {
      chip_data_ = (shift_ & 0x80) != 0;
      shift_ = static_cast<std::uint8_t>(shift_ << 1);
      ++bit_;
    } else if (bit_ == kBits) {
      chip_data_ = true; // for the 65C02 to acknowledge
      ++bit_;
    } else if (refused_) {
      phase_ = Phase::kIdle;
    } else {
      give_byte();
    }
    break;
  }
}

bool I2cBus::take_byte() {
  if (phase_ == Phase::kAddress) {
    device_ = shift_ >> 1;
    reading_ = (shift_ & 1) != 0;
    if (device_ == Smc::kAddress) {
      smc_.start(reading_);
    } else if (device_ == devices::Mcp7940n::kAddress) {
      clock_.start(reading_);
    } else {
      return false;
    }
    return true;
  }
  if (device_ == Smc::kAddress) {
    smc_.write(shift_);
  } else {
    clock_.write(shift_);
  }
  return true;
}

// Fetches the next byte and puts its first bit on the line.
void I2cBus::give_byte() {
  const std::uint8_t value = device_ == Smc::kAddress ? smc_.read() : clock_.read();
  chip_data_ = (value & 0x80) != 0;
  shift_ = static_cast<std::uint8_t>(value << 1);
  bit_ = 1;
}

void I2cBus::sync_state(emu::StateArchive& archive) {
  archive.section("I2cBus", 1, [&] {
    archive.sync("master_clock", master_clock_);
    archive.sync("master_data", master_data_);
    archive.sync("chip_data", chip_data_);
    auto phase = static_cast<std::uint8_t>(phase_);
    archive.sync("phase", phase);
    phase_ = static_cast<Phase>(phase);
    archive.sync("bit", bit_);
    archive.sync("shift", shift_);
    archive.sync("device", device_);
    archive.sync("reading", reading_);
    archive.sync("refused", refused_);
  });
}

} // namespace vitrine::cores::x16
