// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i2c_registers/i2c_registers.h"

namespace vitrine::devices {

void I2cRegisters::set_lines(bool clock, bool data) {
  const Lines before = lines_;
  lines_ = {clock, data};
  if (clock && before.clock) {
    if (data != before.data) {
      // The data moves while the clock is high: a start as it falls, a stop as it rises.
      phase_ = data ? Phase::kIdle : Phase::kAddress;
      drives_low_ = false;
      bits_ = shift_ = 0;
    }
    return;
  }
  if (clock == before.clock || phase_ == Phase::kIdle || phase_ == Phase::kIgnore) {
    return;
  }
  constexpr std::uint8_t kByte = 8;
  if (clock) {
    if (phase_ == Phase::kRead) {
      if (bits_ == kByte && data) {
        phase_ = Phase::kIgnore; // the last byte that the host wants
      }
    } else if (bits_ < kByte) {
      shift_ = static_cast<std::uint8_t>((shift_ << 1) | (data ? 1 : 0));
    }
    ++bits_;
    return;
  }
  // The clock has fallen: time for the chip to change the data.
  if (phase_ == Phase::kRead) {
    if (bits_ > kByte) {
      bits_ = 0;
      shift_ = registers_[pointer_++];
    }
    drives_low_ = bits_ < kByte && (shift_ & (0x80 >> bits_)) == 0;
    return;
  }
  drives_low_ = false;
  if (bits_ == kByte) {
    byte_received();
    drives_low_ = phase_ != Phase::kIgnore;
  } else if (bits_ > kByte) {
    bits_ = 0;
    if (phase_ == Phase::kAddress) {
      if ((shift_ & 1) != 0) {
        phase_ = Phase::kRead;
        shift_ = registers_[pointer_++];
        drives_low_ = (shift_ & 0x80) == 0;
      } else {
        phase_ = Phase::kRegister;
      }
    } else if (phase_ == Phase::kRegister) {
      phase_ = Phase::kWrite;
    }
  }
}

void I2cRegisters::byte_received() {
  switch (phase_) {
  case Phase::kAddress:
    if ((shift_ >> 1) != address_) {
      phase_ = Phase::kIgnore;
    }
    break;
  case Phase::kRegister:
    pointer_ = shift_;
    break;
  case Phase::kWrite:
    if (!fixed_[pointer_]) {
      registers_[pointer_] = shift_;
      ++writes_;
    }
    ++pointer_;
    break;
  default:
    break;
  }
}

void I2cRegisters::sync_state(emu::StateArchive& archive) {
  archive.section("I2cRegisters", 1, [&] {
    archive.sync_array("Registers", std::span(registers_));
    archive.sync("Clock", lines_.clock);
    archive.sync("Data", lines_.data);
    archive.sync("Phase", phase_);
    archive.sync("DrivesLow", drives_low_);
    archive.sync("Shift", shift_);
    archive.sync("Bits", bits_);
    archive.sync("Pointer", pointer_);
    archive.sync("Writes", writes_);
  });
  if (archive.is_reading() && (phase_ > Phase::kIgnore || bits_ > 9)) {
    throw emu::StateError("I2C state out of range");
  }
}

} // namespace vitrine::devices
