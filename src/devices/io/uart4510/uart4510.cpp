// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/uart4510/uart4510.h"

#include <bit>

namespace vitrine::devices {

namespace {

enum Register { kData, kStatus, kControl, kDividerLow, kDividerHigh, kMask, kFlags };
constexpr int kSubintervals = 16;

} // namespace

void Uart4510::reset() {
  status_ = 0;
  control_ = 0;
  mask_ = 0;
  divider_ = 0;
  count_ = 0;
  waiting_full_ = false;
  transmit_left_ = 0;
  transmit_phase_ = 0;
  receiving_ = false;
  txd_ = true;
  rxd_before_ = true;
}

void Uart4510::clock(int periods) {
  if ((control_ & (kTransmitterOn | kReceiverOn)) == 0) {
    return;
  }
  count_ -= periods;
  while (count_ < 0) {
    count_ += divider_ + 1;
    subinterval();
  }
}

void Uart4510::subinterval() {
  if ((control_ & kTransmitterOn) != 0) {
    transmit();
  }
  if ((control_ & kReceiverOn) != 0) {
    receive();
  }
}

bool Uart4510::parity_of(std::uint8_t value) const {
  const bool odd = (std::popcount(value) & 1) != 0;
  return (control_ & kEvenParity) != 0 ? odd : !odd;
}

void Uart4510::transmit() {
  if (transmit_left_ == 0) {
    if (!waiting_full_) {
      return;
    }
    // the start bit, the data from its low end, and a parity bit or a stop bit in its place, then a stop bit
    const int bits = data_bits();
    const auto data = static_cast<std::uint8_t>(waiting_ & (0xFF >> (8 - bits)));
    const int ninth = (control_ & kParity) != 0 && !parity_of(data) ? 0 : 1;
    transmit_bits_ = static_cast<std::uint16_t>(data << 1 | ninth << (bits + 1) | 1 << (bits + 2));
    transmit_left_ = static_cast<std::uint8_t>(bits + 3);
    transmit_phase_ = 0;
    waiting_full_ = false;
  }
  if (transmit_phase_ == 0) {
    txd_ = (transmit_bits_ & 1) != 0;
    transmit_bits_ = static_cast<std::uint16_t>(transmit_bits_ >> 1);
  }
  if (++transmit_phase_ == kSubintervals) {
    transmit_phase_ = 0;
    --transmit_left_;
  }
}

void Uart4510::receive() {
  const bool fell = rxd_before_ && !rxd_;
  rxd_before_ = rxd_;
  if (!receiving_) {
    if (fell) {
      receiving_ = true;
      receive_phase_ = 0;
      receive_count_ = 0;
      receive_bits_ = 0;
    }
    return;
  }
  if (++receive_phase_ != kSubintervals / 2) {
    if (receive_phase_ == kSubintervals) {
      receive_phase_ = 0;
    }
    return;
  }
  // the middle of a bit
  if (receive_count_ == 0 && rxd_) {
    receiving_ = false;  // no start bit after all
    return;
  }
  receive_bits_ = static_cast<std::uint16_t>(receive_bits_ | (rxd_ ? 1 : 0) << receive_count_);
  const int bits = data_bits();
  const int length = 1 + bits + ((control_ & kParity) != 0 ? 1 : 0) + 1;
  if (++receive_count_ < length) {
    return;
  }
  receiving_ = false;
  if ((status_ & kFull) != 0) {
    status_ |= kOverrun;
    return;
  }
  const auto unused = static_cast<std::uint8_t>(~(0xFF >> (8 - bits)));
  const auto data = static_cast<std::uint8_t>(receive_bits_ >> 1 & ~unused);
  if ((control_ & kParity) != 0 && (receive_bits_ >> (bits + 1) & 1) != (parity_of(data) ? 1 : 0)) {
    status_ |= kParityError;
  }
  if (!rxd_) {
    status_ |= kFrameError;
  }
  if ((status_ & (kParityError | kFrameError)) == 0) {
    received_ = data | unused;
    status_ |= kFull;
  }
}

std::uint8_t Uart4510::flags() const {
  const std::uint8_t status = peek(kStatus);
  std::uint8_t result = 0;
  if ((control_ & kTransmitterOn) != 0 && (status & kEmpty) != 0) {
    result |= 0xA0;
  }
  if ((status & (kFull | kOverrun | kParityError | kFrameError)) != 0) {
    result |= 0x50;
  }
  return result;
}

std::uint8_t Uart4510::peek(int reg) const {
  switch (reg) {
  case kData: return received_;
  case kStatus: {
    const bool done = transmit_left_ == 0 && !waiting_full_;
    const bool empty = (status_ & kEndOfTransmission) != 0 ? done : !waiting_full_;
    return static_cast<std::uint8_t>(status_ | (done ? kDone : 0) | (empty ? kEmpty : 0));
  }
  case kControl: return control_;
  case kDividerLow: return static_cast<std::uint8_t>(divider_);
  case kDividerHigh: return static_cast<std::uint8_t>(divider_ >> 8);
  case kMask: return mask_;
  case kFlags: return flags();
  default: return 0xFF;
  }
}

std::uint8_t Uart4510::read(int reg) {
  const std::uint8_t value = peek(reg);
  if (reg == kData) {
    status_ = static_cast<std::uint8_t>(status_ & ~(kFull | kOverrun | kParityError | kFrameError));
  }
  return value;
}

void Uart4510::write(int reg, std::uint8_t value) {
  switch (reg) {
  case kData:
    waiting_ = value;
    waiting_full_ = true;
    status_ = static_cast<std::uint8_t>(status_ & ~kEndOfTransmission);
    break;
  case kStatus:
    status_ = static_cast<std::uint8_t>((status_ & ~(kEndOfTransmission | kIdle)) |
                                        (value & (kEndOfTransmission | kIdle)));
    break;
  case kControl: control_ = value; break;
  case kDividerLow: divider_ = static_cast<std::uint16_t>((divider_ & 0xFF00) | value); break;
  case kDividerHigh: divider_ = static_cast<std::uint16_t>((divider_ & 0x00FF) | value << 8); break;
  case kMask: mask_ = value & 0xF0; break;
  default: break;
  }
}

void Uart4510::sync_state(emu::StateArchive& ar) {
  ar.section("Uart4510", 1, [&] {
    ar.sync("status", status_);
    ar.sync("control", control_);
    ar.sync("mask", mask_);
    ar.sync("divider", divider_);
    ar.sync("count", count_);
    ar.sync("waiting", waiting_);
    ar.sync("waiting_full", waiting_full_);
    ar.sync("received", received_);
    ar.sync("transmit_bits", transmit_bits_);
    ar.sync("transmit_left", transmit_left_);
    ar.sync("transmit_phase", transmit_phase_);
    ar.sync("receive_bits", receive_bits_);
    ar.sync("receive_count", receive_count_);
    ar.sync("receive_phase", receive_phase_);
    ar.sync("receiving", receiving_);
    ar.sync("txd", txd_);
    ar.sync("rxd", rxd_);
    ar.sync("rxd_before", rxd_before_);
  });
}

} // namespace vitrine::devices
