// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x07/serial_unit.h"

#include <algorithm>

namespace vitrine::cores::x07 {
namespace {

constexpr std::uint8_t kSendReady = 0x01;
constexpr std::uint8_t kSendEmpty = 0x04;
constexpr std::uint8_t kOverrun = 0x10;
constexpr std::uint8_t kFramingError = 0x20;
constexpr std::uint8_t kErrors = 0x38;

constexpr int kQuarters = 4;

} // namespace

void SerialUnit::reset(std::int64_t now) {
  command_ = 0;
  status_ = kSendReady | kSendEmpty;
  frame_bits_ = 0;
  phase_ = 0;
  bit_ = true;
  next_ = now;
  edge_ = now;
  long_waves_ = short_waves_ = bits_in_ = 0;
}

void SerialUnit::set_speed(int count, bool cassette) {
  constexpr int kCountCycles = 10;
  constexpr int kConnectorClocks = 16; // to a bit
  quarter_ = std::max<std::int64_t>(
      static_cast<std::int64_t>(count) * kCountCycles * (cassette ? 1 : kConnectorClocks) / kQuarters, 1);
  cassette_ = cassette;
}

void SerialUnit::write_command(std::uint8_t value) {
  constexpr std::uint8_t kMode = 0x80;
  constexpr std::uint8_t kClearErrors = 0x10;
  if ((value & kMode) != 0) {
    return;
  }
  command_ = value;
  if ((value & kClearErrors) != 0) {
    status_ = static_cast<std::uint8_t>(status_ & ~kErrors);
  }
}

void SerialUnit::send() { status_ = static_cast<std::uint8_t>(status_ & ~(kSendReady | kSendEmpty)); }

void SerialUnit::run_to(std::int64_t now, bool ear) {
  while (next_ <= now) {
    next_quarter();
    next_ += quarter_;
  }
  if (cassette_ && ear != ear_) {
    hear(now - edge_);
    edge_ = now;
  }
  ear_ = ear;
}

// A zero is one wave in a bit's time and a one two. Ones go on when there is nothing to send.
void SerialUnit::next_quarter() {
  constexpr std::uint8_t kSendOn = 0x01;
  constexpr int kStartBits = 1;
  constexpr int kDataBits = 8;
  constexpr int kStopBits = 3;
  if (phase_ == 0) {
    if (frame_bits_ == 0 && (status_ & kSendReady) == 0 && (command_ & kSendOn) != 0) {
      frame_ = static_cast<std::uint16_t>((waiting_ | 0x700) << kStartBits);
      frame_bits_ = kStartBits + kDataBits + kStopBits;
      status_ |= kSendReady;
    } else if (frame_bits_ == 0 && (status_ & kSendReady) != 0) {
      status_ |= kSendEmpty;
    }
    bit_ = frame_bits_ == 0 || (frame_ & 1) != 0;
    if (frame_bits_ > 0) {
      frame_ = static_cast<std::uint16_t>(frame_ >> 1);
      --frame_bits_;
    }
  }
  output_ = bit_ ? (phase_ & 1) == 0 : phase_ < 2;
  phase_ = static_cast<std::uint8_t>((phase_ + 1) % kQuarters);
}

// A half wave: two long ones are a zero, four short ones a one.
void SerialUnit::hear(std::int64_t length) {
  if (2 * length > 3 * quarter_) {
    short_waves_ = 0;
    if (++long_waves_ == 2) {
      long_waves_ = 0;
      receive(false);
    }
  } else {
    long_waves_ = 0;
    if (++short_waves_ == 4) {
      short_waves_ = 0;
      receive(true);
    }
  }
}

void SerialUnit::receive(bool bit) {
  constexpr std::uint8_t kReceiveOn = 0x04;
  constexpr int kDataBits = 8;
  if ((command_ & kReceiveOn) == 0) {
    bits_in_ = 0;
  } else if (bits_in_ == 0) {
    bits_in_ = bit ? 0 : 1;
  } else if (bits_in_ <= kDataBits) {
    shift_ = static_cast<std::uint8_t>((shift_ >> 1) | (bit ? 0x80 : 0));
    ++bits_in_;
  } else {
    bits_in_ = 0;
    status_ |= static_cast<std::uint8_t>((received() ? kOverrun : 0) | (bit ? 0 : kFramingError) | kReceived);
    data_ = shift_;
  }
}

void SerialUnit::sync_state(emu::StateArchive& archive) {
  archive.section("x07_serial", 1, [&] {
    archive.sync("cassette", cassette_);
    archive.sync("quarter", quarter_);
    archive.sync("command", command_);
    archive.sync("status", status_);
    archive.sync("waiting", waiting_);
    archive.sync("frame", frame_);
    archive.sync("frame_bits", frame_bits_);
    archive.sync("phase", phase_);
    archive.sync("bit", bit_);
    archive.sync("output", output_);
    archive.sync("next", next_);
    archive.sync("ear", ear_);
    archive.sync("edge", edge_);
    archive.sync("long_waves", long_waves_);
    archive.sync("short_waves", short_waves_);
    archive.sync("bits_in", bits_in_);
    archive.sync("shift", shift_);
    archive.sync("data", data_);
  });
}

} // namespace vitrine::cores::x07
