// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Dirk Best
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px4.cpp (GPL-2.0-or-later), its ART: the registers' bits and the speeds.

#include "cores/px4/serial_unit.h"

#include <iterator>

namespace vitrine::cores::px4 {
namespace {

constexpr std::uint8_t kSendReady = 0x01; // the output register is free
constexpr std::uint8_t kReceived = 0x02;
constexpr std::uint8_t kSendEmpty = 0x04; // nothing on its way either
constexpr std::uint8_t kParityError = 0x08;
constexpr std::uint8_t kOverrun = 0x10;
constexpr std::uint8_t kFramingError = 0x20;
constexpr std::uint8_t kNoDataSet = 0x80; // nothing is on the RS-232 connector

constexpr std::uint8_t kSendOn = 0x01;
constexpr std::uint8_t kReceiveOn = 0x04;

constexpr int kReceiveBauds[] = {110, 150, 300, 600, 1200, 2400, 4800, 9600, 75, 1200, 19200, 38400, 200};
constexpr int kSendBauds[] = {110, 150, 300, 600, 1200, 2400, 4800, 9600, 1200, 75, 19200, 38400, 200};

} // namespace

void SerialUnit::reset() {
  send_baud_ = receive_baud_ = 9600;
  bits_ = 10;
  command_ = 0;
  status_ = kSendReady | kSendEmpty | kNoDataSet;
  arrived_ = 0xFF;
}

void SerialUnit::set_speed(int number) {
  if (number < static_cast<int>(std::size(kSendBauds))) {
    send_baud_ = kSendBauds[number];
    receive_baud_ = kReceiveBauds[number];
  }
}

void SerialUnit::write_mode(std::uint8_t value) {
  const int data = (value & 0x04) != 0 ? 8 : 7;
  const int parity = (value & 0x10) != 0 ? 1 : 0;
  const int stop = (value & 0x80) != 0 ? 2 : 1;
  bits_ = 1 + data + parity + stop;
}

void SerialUnit::write_command(std::uint8_t value) {
  constexpr std::uint8_t kClearErrors = 0x10;
  command_ = value;
  if ((value & kClearErrors) != 0) {
    status_ = static_cast<std::uint8_t>(status_ & ~(kParityError | kOverrun | kFramingError));
  }
}

void SerialUnit::write_data(std::uint8_t value, std::int64_t now) {
  if ((command_ & kSendOn) != 0 && (status_ & kSendEmpty) != 0) {
    leaving_ = value;
    sent_at_ = now + character(send_baud_);
    status_ = static_cast<std::uint8_t>(status_ & ~kSendEmpty);
  } else {
    waiting_ = value;
    status_ = static_cast<std::uint8_t>(status_ & ~kSendReady);
  }
}

std::uint8_t SerialUnit::read_data() {
  status_ = static_cast<std::uint8_t>(status_ & ~kReceived);
  return arrived_;
}

bool SerialUnit::received() const { return (status_ & kReceived) != 0; }

std::optional<std::uint8_t> SerialUnit::run_to(std::int64_t now) {
  const bool empty = (status_ & kSendEmpty) != 0;
  if (!empty && now < sent_at_) {
    return std::nullopt;
  }
  const std::uint8_t sent = leaving_;
  status_ |= kSendEmpty;
  if ((status_ & kSendReady) == 0 && (command_ & kSendOn) != 0) {
    leaving_ = waiting_;
    sent_at_ = now + character(send_baud_);
    status_ = static_cast<std::uint8_t>((status_ & ~kSendEmpty) | kSendReady);
  }
  return empty ? std::nullopt : std::optional(sent);
}

bool SerialUnit::can_receive(std::int64_t now) const { return (command_ & kReceiveOn) != 0 && now >= next_arrival_; }

void SerialUnit::receive(std::uint8_t value, std::int64_t now) {
  status_ |= received() ? kReceived | kOverrun : kReceived;
  arrived_ = value;
  next_arrival_ = now + character(receive_baud_);
}

void SerialUnit::sync_state(emu::StateArchive& archive) {
  archive.section("px4_serial", 1, [&] {
    archive.sync("send_baud", send_baud_);
    archive.sync("receive_baud", receive_baud_);
    archive.sync("bits", bits_);
    archive.sync("command", command_);
    archive.sync("status", status_);
    archive.sync("waiting", waiting_);
    archive.sync("leaving", leaving_);
    archive.sync("arrived", arrived_);
    archive.sync("sent_at", sent_at_);
    archive.sync("next_arrival", next_arrival_);
  });
}

} // namespace vitrine::cores::px4
