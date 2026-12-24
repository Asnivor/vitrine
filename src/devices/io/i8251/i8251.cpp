// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8251/i8251.h"

#include <bit>

namespace vitrine::devices {

void I8251::reset() {
  expecting_ = Expecting::Mode;
  mode_ = 0;
  command_ = 0;
  errors_ = 0;
  sent_ = -1;
  received_ = false;
  waiting_ = false;
  receive_clocks_ = -1;
  receive_shift_ = 0;
  send_end_ = INT64_MAX;
}

int I8251::character_half_bits() const {
  // A start bit, 5 to 8 of data, a parity bit, and the stop bits in halves.
  const int data = 5 + (mode_ >> 2 & 3);
  const int parity = mode_ >> 4 & 1;
  const int half_stops = (mode_ >> 6 & 3) == 0 ? 2 : (mode_ >> 6 & 3) + 1;
  return (1 + data + parity) * 2 + half_stops;
}

int I8251::clocks_per_bit() const {
  switch (mode_ & 3) {
  case 2:
    return 16;
  case 3:
    return 64;
  default:
    return 1;
  }
}

bool I8251::transmit_line() const {
  if (send_end_ == INT64_MAX) {
    return (command_ & kSendBreak) == 0;
  }
  const auto bit = static_cast<int>((clock_ - (send_end_ - character_clocks())) / clocks_per_bit());
  if (bit == 0) {
    return false;
  }
  const int data = 5 + (mode_ >> 2 & 3);
  if (bit <= data) {
    return (sending_ >> (bit - 1) & 1) != 0;
  }
  if (bit == data + 1 && (mode_ & 0x10) != 0) {
    const int ones = std::popcount(static_cast<unsigned>(sending_ & ((1 << data) - 1)));
    const bool even = (mode_ & 0x20) != 0;
    return (ones % 2 != 0) == even;
  }
  return true;
}

void I8251::start_sending() {
  if (waiting_ && send_end_ == INT64_MAX && (command_ & kTransmitEnable) != 0) {
    sending_ = waiting_data_;
    waiting_ = false;
    send_end_ = clock_ + character_clocks();
  }
}

void I8251::run_to(std::int64_t clock) {
  while (send_end_ <= clock) {
    clock_ = send_end_;
    send_end_ = INT64_MAX;
    sent_ = sending_;
    start_sending();
  }
  clock_ = clock;
}

std::uint8_t I8251::status() const {
  int value = errors_;
  if (!waiting_) {
    value |= kTransmitReady;
  }
  if (transmit_empty()) {
    value |= kTransmitEmpty;
  }
  if (received_) {
    value |= kReceiveReady;
  }
  if (data_set_ready_) {
    value |= kDataSetReady;
  }
  return static_cast<std::uint8_t>(value);
}

std::uint8_t I8251::read_data() {
  received_ = false;
  return receive_data_;
}

void I8251::write_control(std::uint8_t value) {
  switch (expecting_) {
  case Expecting::Mode:
    mode_ = value;
    if ((value & 3) == 0) {
      // Synchronous: one sync character or two follow. The machine only has asynchronous lines.
      expecting_ = (value & 0x80) != 0 ? Expecting::SecondSync : Expecting::FirstSync;
    } else {
      expecting_ = Expecting::Command;
    }
    return;
  case Expecting::FirstSync:
    expecting_ = Expecting::SecondSync;
    return;
  case Expecting::SecondSync:
    expecting_ = Expecting::Command;
    return;
  case Expecting::Command:
    break;
  }
  if ((value & kInternalReset) != 0) {
    reset();
    return;
  }
  command_ = value;
  if ((value & kErrorReset) != 0) {
    errors_ = 0;
  }
  start_sending();
}

void I8251::write_data(std::uint8_t value) {
  waiting_data_ = value;
  waiting_ = true;
  start_sending();
}

void I8251::receive(std::uint8_t value, bool framing_error) {
  if (expecting_ != Expecting::Command || (command_ & kReceiveEnable) == 0) {
    return;
  }
  if (received_) {
    errors_ |= kOverrun;
  }
  if (framing_error) {
    errors_ |= kFramingError;
  }
  receive_data_ = value;
  received_ = true;
}

void I8251::receive_clock(bool line) {
  if (expecting_ != Expecting::Command || (mode_ & 3) == 0) {
    receive_clocks_ = -1;
    return;
  }
  if (receive_clocks_ < 0) {
    if (line) {
      return;
    }
    receive_shift_ = 0;
  }
  ++receive_clocks_;
  // Each bit is looked at in its middle.
  const int clocks = clocks_per_bit();
  if (receive_clocks_ % clocks != clocks / 2) {
    return;
  }
  const int bit = receive_clocks_ / clocks;
  const int data = 5 + (mode_ >> 2 & 3);
  const int parity = mode_ >> 4 & 1;
  if (bit == 0) {
    if (line) {
      receive_clocks_ = -1; // no start bit after all
    }
    return;
  }
  if (bit <= data + parity) {
    receive_shift_ |= (line ? 1 : 0) << (bit - 1);
    return;
  }
  receive_clocks_ = -1;
  if ((command_ & kReceiveEnable) == 0) {
    return;
  }
  const bool even = (mode_ & 0x20) != 0;
  const int ones = std::popcount(static_cast<unsigned>(receive_shift_));
  if (parity != 0 && (ones % 2 == 0) != even) {
    errors_ |= kParityError;
  }
  receive(static_cast<std::uint8_t>(receive_shift_ & ((1 << data) - 1)), !line);
}

int I8251::take_sent() {
  const int value = sent_;
  sent_ = -1;
  return value;
}

void I8251::sync_state(emu::StateArchive& archive) {
  archive.section("i8251", 2, [&] {
    archive.sync("expecting", expecting_);
    archive.sync("mode", mode_);
    archive.sync("command", command_);
    archive.sync("errors", errors_);
    archive.sync("receive_data", receive_data_);
    archive.sync("waiting_data", waiting_data_);
    archive.sync("sending", sending_);
    archive.sync("sent", sent_);
    archive.sync("received", received_);
    archive.sync("waiting", waiting_);
    archive.sync("data_set_ready", data_set_ready_);
    archive.sync("clock", clock_);
    archive.sync("send_end", send_end_);
    if (!archive.is_reading() || archive.section_version() >= 2) {
      archive.sync("receive_clocks", receive_clocks_);
      archive.sync("receive_shift", receive_shift_);
    }
  });
}

} // namespace vitrine::devices
