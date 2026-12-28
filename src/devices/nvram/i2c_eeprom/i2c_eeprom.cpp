// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/i2c_eeprom/i2c_eeprom.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kErased = 0xFF;
constexpr std::size_t kLargestWithOneByte = 0x800; // the 24C16; above it an address is two bytes
constexpr std::uint8_t kDeviceCode = 0xA0;
constexpr std::uint8_t kReadBit = 0x01;
constexpr std::uint8_t kByteBits = 8;

} // namespace

I2cEeprom::I2cEeprom(std::size_t size)
    : memory_(size, kErased), page_(size > kLargestWithOneByte ? 64
                                    : size > 0x100             ? 16
                                                               : 8) {}

void I2cEeprom::set_contents(std::span<const std::uint8_t> bytes) {
  std::fill(memory_.begin(), memory_.end(), kErased);
  std::copy_n(bytes.begin(), std::min(bytes.size(), memory_.size()), memory_.begin());
}

void I2cEeprom::update(bool clock, bool data) {
  if (clock_ && clock) {
    if (data_ && !data) { // a start
      phase_ = kDevice;
      bits_ = 0;
      output_ = true;
    } else if (!data_ && data) { // a stop
      phase_ = kIdle;
      output_ = true;
    }
  } else if (clock && phase_ != kIdle) {
    clock_rises(data);
  } else if (clock_ && phase_ != kIdle) {
    clock_falls();
  }
  clock_ = clock;
  data_ = data;
}

void I2cEeprom::clock_rises(bool data) {
  if (phase_ == kRead) {
    acknowledged_ = !data;
  } else if (bits_ < kByteBits) {
    shift_ = static_cast<std::uint8_t>(shift_ << 1 | (data ? 1 : 0));
  }
  ++bits_;
}

void I2cEeprom::clock_falls() {
  if (bits_ > kByteBits) { // the acknowledge is over
    bits_ = 0;
    output_ = true;
    if (phase_ == kRead) {
      if (acknowledged_) {
        load_byte();
      } else {
        phase_ = kIdle;
      }
      return;
    }
    phase_ = next_;
    if (phase_ == kRead) {
      load_byte();
    }
  } else if (phase_ == kRead) {
    output_ = bits_ == kByteBits || ((shift_ >> (kByteBits - 1 - bits_)) & 1) != 0;
  } else if (bits_ == kByteBits) {
    if (take_byte()) {
      output_ = false;
    } else {
      phase_ = kIdle; // not for this chip
    }
  }
}

bool I2cEeprom::take_byte() {
  const std::uint32_t last = static_cast<std::uint32_t>(memory_.size() - 1);
  switch (phase_) {
  case kDevice:
    if ((shift_ & 0xF0) != kDeviceCode) {
      return false;
    }
    next_ = (shift_ & kReadBit) != 0 ? kRead : memory_.size() > kLargestWithOneByte ? kAddressHigh : kAddressLow;
    if (next_ == kAddressLow) {
      address_ = ((shift_ & 0x0Eu) << 7) & last; // the 24C04 to 24C16 have the address's upper bits here
    }
    break;
  case kAddressHigh:
    address_ = (static_cast<std::uint32_t>(shift_) << 8) & last;
    next_ = kAddressLow;
    break;
  case kAddressLow:
    address_ = ((address_ & ~0xFFu) | shift_) & last;
    next_ = kWrite;
    break;
  default: {
    memory_[address_] = shift_;
    const std::uint32_t within = static_cast<std::uint32_t>(page_ - 1);
    address_ = (address_ & ~within) | ((address_ + 1) & within);
    next_ = kWrite;
    break;
  }
  }
  return true;
}

void I2cEeprom::load_byte() {
  shift_ = memory_[address_];
  address_ = (address_ + 1) & static_cast<std::uint32_t>(memory_.size() - 1);
  output_ = (shift_ & 0x80) != 0;
}

void I2cEeprom::sync_state(emu::StateArchive& archive) {
  archive.section("i2c_eeprom", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("address", address_);
    archive.sync("phase", phase_);
    archive.sync("next", next_);
    archive.sync("shift", shift_);
    archive.sync("bits", bits_);
    archive.sync("clock", clock_);
    archive.sync("data", data_);
    archive.sync("output", output_);
    archive.sync("acknowledged", acknowledged_);
  });
  address_ &= static_cast<std::uint32_t>(memory_.size() - 1);
}

} // namespace vitrine::devices
