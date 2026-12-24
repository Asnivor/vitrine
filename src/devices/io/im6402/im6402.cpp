// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/im6402/im6402.h"

namespace vitrine::devices {
namespace {

constexpr int kLongStop = 0x01;     // SBS
constexpr int kParityInhibit = 0x04; // PI

// Bits of data in a character: 5 to 8.
int data_bits(int control) { return 5 + (control >> 3 & 3); }

} // namespace

void Im6402::reset() {
  sent_ = -1;
  received_ = false;
  overrun_ = false;
  waiting_ = false;
  send_end_ = INT64_MAX;
}

std::uint8_t Im6402::data_mask() const { return static_cast<std::uint8_t>((1 << data_bits(control_)) - 1); }

int Im6402::character_clocks() const {
  constexpr int kClocksPerBit = 16;
  const int data = data_bits(control_);
  const int parity = (control_ & kParityInhibit) != 0 ? 0 : 1;
  const int whole = (1 + data + parity + 1) * kClocksPerBit;
  if ((control_ & kLongStop) == 0) {
    return whole;
  }
  // The long stop is of one and a half bits with five of data, or else of two.
  return whole + (data == 5 ? kClocksPerBit / 2 : kClocksPerBit);
}

void Im6402::start_sending() {
  if (waiting_ && send_end_ == INT64_MAX) {
    sending_ = waiting_data_;
    waiting_ = false;
    send_end_ = clock_ + character_clocks();
  }
}

void Im6402::run_to(std::int64_t clock) {
  while (send_end_ <= clock) {
    clock_ = send_end_;
    send_end_ = INT64_MAX;
    sent_ = sending_;
    start_sending();
  }
  clock_ = clock;
}

void Im6402::write_data(std::uint8_t value) {
  waiting_data_ = value & data_mask();
  waiting_ = true;
  start_sending();
}

std::uint8_t Im6402::read_data() {
  received_ = false;
  return receive_data_;
}

void Im6402::receive(std::uint8_t value) {
  overrun_ = received_;
  receive_data_ = value & data_mask();
  received_ = true;
}

int Im6402::take_sent() {
  const int value = sent_;
  sent_ = -1;
  return value;
}

void Im6402::sync_state(emu::StateArchive& archive) {
  archive.section("im6402", 1, [&] {
    archive.sync("control", control_);
    archive.sync("receive_data", receive_data_);
    archive.sync("waiting_data", waiting_data_);
    archive.sync("sending", sending_);
    archive.sync("sent", sent_);
    archive.sync("received", received_);
    archive.sync("overrun", overrun_);
    archive.sync("waiting", waiting_);
    archive.sync("clock", clock_);
    archive.sync("send_end", send_end_);
  });
}

} // namespace vitrine::devices
