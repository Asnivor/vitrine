// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/x24c01/x24c01.h"

#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kByte = 8;
constexpr std::uint8_t kLast = 7;
constexpr std::uint8_t kPage = 4; // a write goes round in it

} // namespace

void X24c01::update(bool clock, bool data) {
  const bool was_high = std::exchange(clock_, clock);
  const bool was_data = std::exchange(data_, data);
  if (was_high && clock) {
    if (was_data && !data) { // start
      phase_ = kAddress;
      bits_ = 0;
      shift_ = 0;
      output_ = true;
    } else if (!was_data && data) { // stop
      phase_ = kIdle;
      output_ = true;
    }
    return;
  }
  if (phase_ == kIdle || was_high == clock) {
    return;
  }
  if (clock) {
    if (bits_ < kByte) {
      shift_ = static_cast<std::uint8_t>(shift_ << 1 | (data ? 1 : 0));
      ++bits_;
    } else {
      ++bits_;
      if (phase_ == kRead && data) { // not acknowledged: that was the last
        phase_ = kIdle;
      }
    }
    return;
  }
  // The clock falls: what the chip puts out changes
  if (bits_ == kByte) {
    if (phase_ == kRead) {
      output_ = true;
      return;
    }
    output_ = false;
    if (phase_ == kAddress) {
      address_ = shift_ >> 1;
    } else {
      memory_[address_] = shift_;
      address_ = static_cast<std::uint8_t>((address_ & ~(kPage - 1)) | ((address_ + 1) & (kPage - 1)));
    }
    return;
  }
  if (bits_ > kByte) {
    bits_ = 0;
    if (phase_ == kAddress) {
      phase_ = (shift_ & 1) != 0 ? kRead : kWrite;
    } else if (phase_ == kRead) {
      address_ = (address_ + 1) & (kSize - 1);
    }
  }
  output_ = phase_ != kRead || (memory_[address_] >> (kLast - bits_) & 1) != 0;
}

void X24c01::sync_state(emu::StateArchive& archive) {
  archive.section("x24c01", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("address", address_);
    archive.sync("phase", phase_);
    archive.sync("shift", shift_);
    archive.sync("bits", bits_);
    archive.sync("clock", clock_);
    archive.sync("data", data_);
    archive.sync("output", output_);
  });
  if (archive.is_reading()) {
    address_ &= kSize - 1;
    if (bits_ > kByte + 1) {
      bits_ = 0;
    }
  }
}

} // namespace vitrine::devices
