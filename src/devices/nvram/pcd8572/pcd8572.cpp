// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/PCD8572.cpp, GPL-3.0

#include "devices/nvram/pcd8572/pcd8572.h"

#include <algorithm>

namespace vitrine::devices {

void Pcd8572::set_contents(std::span<const std::uint8_t> data) {
  ram_.fill(0);
  std::copy_n(data.begin(), std::min<std::size_t>(data.size(), ram_.size()), ram_.begin());
}

// A bit on each falling clock edge, most significant first: true when the eighth is in.
bool Pcd8572::received_value(bool clock, bool data) {
  if (old_clock_ && !clock) {
    if (value_mask_ == 0) {
      value_mask_ = 0x80;
    }
    value_ = data ? static_cast<std::uint8_t>(value_ | value_mask_) : static_cast<std::uint8_t>(value_ & ~value_mask_);
    value_mask_ = static_cast<std::uint8_t>(value_mask_ >> 1);
    return value_mask_ == 0;
  }
  return false;
}

void Pcd8572::update(bool clock, bool data) {
  if (old_clock_ && clock) {
    if (old_data_ && !data) {
      value_mask_ = 0;  // START
      state_ = kStartReceiveSlaveAddress;
    } else if (!old_data_ && data) {
      state_ = kIdle;  // STOP
    }
  }

  switch (state_) {
  case kIdle: break;
  case kStartReceiveSlaveAddress:
    if (!clock) {
      state_ = kReceiveSlaveAddress;
    }
    break;
  case kReceiveSlaveAddress:
    if (received_value(clock, data)) {
      if ((value_ & 0x0E) != 0) {
        state_ = kIdle;  // another chip's address
      } else if ((value_ & 1) != 0) {
        send_acknowledge(kSendData);  // reading on from the current address
      } else {
        send_acknowledge(kReceiveWordAddress);
      }
    }
    break;
  case kSendAcknowledge:
    if (clock) {
      data_output_ = false;
    } else if (old_clock_) {
      data_output_ = true;  // the line let go after the acknowledge's clock (the datasheet; b2 keeps it low)
      state_ = next_state_;
      next_state_ = kIdle;
    }
    break;
  case kReceiveWordAddress:
    if (received_value(clock, data)) {
      address_ = value_;
      send_acknowledge(kReceiveData);
    }
    break;
  case kReceiveData:
    if (received_value(clock, data)) {
      ram_[address_ & 0x7F] = value_;
      ++address_;
      send_acknowledge(kReceiveData);
    }
    break;
  case kSendData:
    if (value_mask_ == 0) {
      value_ = ram_[address_ & 0x7F];
      value_mask_ = 0x80;
    }
    if (!old_clock_ && clock) {
      data_output_ = (value_ & value_mask_) != 0;
      bit_sent_ = true;
    }
    // (only a clock that carried a bit moves on: the acknowledge's own clock, which brought the chip
    // here, falls before the first bit is out; b2 counts it, so a second byte read in turn came out a
    // bit late)
    if (old_clock_ && !clock && bit_sent_) {
      bit_sent_ = false;
      value_mask_ = static_cast<std::uint8_t>(value_mask_ >> 1);
      if (value_mask_ == 0) {
        data_output_ = true;  // let go, for the master's acknowledge
        state_ = kReceiveAcknowledge;
      }
    }
    break;
  case kReceiveAcknowledge:
    if (old_clock_ && clock && !data) {
      ++address_;
      state_ = kSendData;
    }
    break;
  default: break;
  }

  old_clock_ = clock;
  old_data_ = data;
}

void Pcd8572::sync_state(emu::StateArchive& ar) {
  ar.section("PCD8572", 1, [&] {
    ar.sync_array("ram", std::span(ram_));
    ar.sync("old_clock", old_clock_);
    ar.sync("old_data", old_data_);
    ar.sync("value", value_);
    ar.sync("value_mask", value_mask_);
    ar.sync("data_output", data_output_);
    ar.sync("bit_sent", bit_sent_);
    ar.sync("address", address_);
    ar.sync("state", state_);
    ar.sync("next_state", next_state_);
  });
}

} // namespace vitrine::devices
