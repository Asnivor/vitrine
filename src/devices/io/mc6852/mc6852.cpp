// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/mc6852.cpp and mc6852.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6852/mc6852.h"

#include <span>

namespace vitrine::devices {
namespace {

// Control register 1.
constexpr int kReceiverReset = 0x01;
constexpr int kTransmitterReset = 0x02;
constexpr int kStripSync = 0x04;
constexpr int kClearSync = 0x08;
constexpr int kTransmitInterrupt = 0x10;
constexpr int kReceiveInterrupt = 0x20;

// Control register 2.
constexpr int kPinControl = 0x03;
constexpr int kOneByte = 0x04;
constexpr int kSendSync = 0x40;
constexpr int kErrorInterrupt = 0x80;

// Control register 3.
constexpr int kClearUnderflow = 0x08;

constexpr std::uint8_t kMark = 0xFF;
constexpr int kWordBits = 8;

} // namespace

void Mc6852::Queue::put(std::uint8_t value) {
  bytes[count] = value;
  ++count;
}

std::uint8_t Mc6852::Queue::take() {
  const std::uint8_t first = bytes[0];
  bytes[0] = bytes[1];
  bytes[1] = bytes[2];
  --count;
  return first;
}

void Mc6852::reset() {
  control_[0] = static_cast<std::uint8_t>(control_[0] | kReceiverReset | kTransmitterReset);
  control_[1] &= static_cast<std::uint8_t>(~(kErrorInterrupt | kPinControl));
  transmit_.count = 0;
  receive_.count = 0;
  errors_ = 0;
  transmit_shift_ = kMark;
  transmit_bits_ = 0;
  receive_shift_ = 0;
  receive_bits_ = 0;
  in_sync_ = false;
}

int Mc6852::threshold() const { return (control_[1] & kOneByte) != 0 ? 1 : 2; }

bool Mc6852::terminal_ready_pin() const { return (control_[1] & kPinControl) == 0; }

std::uint8_t Mc6852::status() const {
  int value = errors_;
  if (receive_.count >= threshold()) {
    value |= kReceived;
  }
  const int room = static_cast<int>(transmit_.bytes.size()) - transmit_.count;
  if ((control_[0] & kTransmitterReset) == 0 && room >= threshold()) {
    value |= kRoom;
  }
  if (((control_[0] & kTransmitInterrupt) != 0 && (value & kRoom) != 0) ||
      ((control_[0] & kReceiveInterrupt) != 0 && (value & kReceived) != 0) ||
      ((control_[1] & kErrorInterrupt) != 0 && errors_ != 0)) {
    value |= kInterrupt;
  }
  return static_cast<std::uint8_t>(value);
}

std::uint8_t Mc6852::read(bool data) {
  if (data) {
    return receive_.count > 0 ? receive_.take() : std::uint8_t{0};
  }
  const std::uint8_t value = status();
  errors_ &= static_cast<std::uint8_t>(~kOverrun);
  return value;
}

void Mc6852::write(bool data, std::uint8_t value) {
  if (!data) {
    if ((value & kReceiverReset) != 0) {
      errors_ &= static_cast<std::uint8_t>(~kOverrun);
      receive_.count = 0;
      receive_bits_ = 0;
      in_sync_ = false;
    }
    if ((value & kTransmitterReset) != 0) {
      errors_ &= static_cast<std::uint8_t>(~kUnderflow);
      transmit_.count = 0;
      transmit_bits_ = 0;
    }
    if ((value & kClearSync) != 0) {
      in_sync_ = false;
    }
    control_[0] = value;
    return;
  }
  switch (control_[0] >> 6) { // the address control bits
  case 0: control_[1] = value; break;
  case 1:
    control_[2] = value;
    if ((value & kClearUnderflow) != 0) {
      errors_ &= static_cast<std::uint8_t>(~kUnderflow);
    }
    break;
  case 2: sync_code_ = value; break;
  default:
    if (!transmit_.full()) {
      transmit_.put(value);
    }
    break;
  }
}

bool Mc6852::clock_transmitter() {
  if ((control_[0] & kTransmitterReset) != 0) {
    return true;
  }
  if (transmit_bits_ == 0) {
    transmit_bits_ = kWordBits;
    if (transmit_.count > 0) {
      transmit_shift_ = transmit_.take();
    } else if ((control_[1] & kSendSync) != 0) {
      errors_ |= kUnderflow;
      transmit_shift_ = sync_code_;
    } else {
      transmit_shift_ = kMark;
    }
  }
  const bool bit = (transmit_shift_ & 1) != 0;
  transmit_shift_ >>= 1;
  --transmit_bits_;
  return bit;
}

void Mc6852::clock_receiver(bool bit) {
  if ((control_[0] & (kReceiverReset | kClearSync)) != 0) {
    return;
  }
  receive_shift_ = static_cast<std::uint8_t>(receive_shift_ >> 1 | (bit ? 0x80 : 0));
  if (!in_sync_) {
    in_sync_ = receive_shift_ == sync_code_;
    receive_bits_ = 0;
    return;
  }
  ++receive_bits_;
  if (receive_bits_ == kWordBits) {
    receive_bits_ = 0;
    receive(receive_shift_);
  }
}

void Mc6852::receive(std::uint8_t value) {
  if ((control_[0] & kStripSync) != 0 && value == sync_code_) {
    return;
  }
  if (receive_.full()) {
    errors_ |= kOverrun;
    return;
  }
  receive_.put(value);
}

void Mc6852::sync_state(emu::StateArchive& archive) {
  archive.section("mc6852", 1, [&] {
    archive.sync_array("control", std::span(control_));
    archive.sync("sync_code", sync_code_);
    archive.sync_array("transmit", std::span(transmit_.bytes));
    archive.sync("transmit_count", transmit_.count);
    archive.sync_array("receive", std::span(receive_.bytes));
    archive.sync("receive_count", receive_.count);
    archive.sync("errors", errors_);
    archive.sync("transmit_shift", transmit_shift_);
    archive.sync("transmit_bits", transmit_bits_);
    archive.sync("receive_shift", receive_shift_);
    archive.sync("receive_bits", receive_bits_);
    archive.sync("in_sync", in_sync_);
    if (archive.is_reading()) {
      transmit_.count = static_cast<std::uint8_t>(transmit_.count % (transmit_.bytes.size() + 1));
      receive_.count = static_cast<std::uint8_t>(receive_.count % (receive_.bytes.size() + 1));
    }
  });
}

} // namespace vitrine::devices
