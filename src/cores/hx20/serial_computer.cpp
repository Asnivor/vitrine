// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/hx20/serial_computer.h"

#include <cstddef>

namespace vitrine::cores::hx20 {
namespace {

constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kEndOfFile = 0x1A;

constexpr int kDataBits = 8;
constexpr int kStopBit = kDataBits + 1;
constexpr int kFrameBits = 11; // a start bit, eight data bits and two stop bits
constexpr int kStartsAfter = 5; // a fifth of a second once the port is open

} // namespace

SerialComputer::SerialComputer(int clock_hz, int baud) : clock_hz_(clock_hz), baud_(baud) {}

void SerialComputer::insert(std::span<const std::uint8_t> file) {
  text_.clear();
  std::uint8_t last = kLineFeed;
  const auto end_line = [&] {
    text_.push_back(kReturn);
    text_.push_back(kLineFeed);
  };
  for (const std::uint8_t byte : file) {
    if (byte == kEndOfFile) {
      break;
    }
    if (byte == kReturn || (byte == kLineFeed && last != kReturn)) {
      end_line();
    } else if (byte != kLineFeed) {
      text_.push_back(byte);
    }
    last = byte;
  }
  if (!text_.empty()) {
    if (text_.back() != kLineFeed) {
      end_line();
    }
    text_.push_back(kEndOfFile);
  }
  rewind();
}

void SerialComputer::rewind() {
  position_ = 0;
  bit_ = 0;
  level_ = true;
  to_bit_ = std::int64_t{clock_hz_} * baud_ / kStartsAfter;
}

void SerialComputer::set_lines(bool driver, bool request) {
  if (driver && !driver_) {
    rewind();
  }
  driver_ = driver;
  request_ = request;
}

void SerialComputer::advance(int cycles) {
  if (!driver_ || position_ >= text_.size()) {
    level_ = true;
    return;
  }
  to_bit_ -= std::int64_t{cycles} * baud_;
  while (to_bit_ <= 0) {
    if (bit_ == 0 && !request_) {
      to_bit_ = 0;
      return;
    }
    to_bit_ += clock_hz_;
    next_bit();
    if (position_ >= text_.size()) {
      return;
    }
  }
}

void SerialComputer::next_bit() {
  if (bit_ == 0) {
    level_ = false;
  } else if (bit_ < kStopBit) {
    level_ = ((text_[position_] >> (bit_ - 1)) & 1) != 0;
  } else {
    level_ = true;
  }
  ++bit_;
  if (bit_ == kFrameBits) {
    bit_ = 0;
    ++position_;
  }
}

void SerialComputer::sync_state(emu::StateArchive& archive) {
  archive.section("serial_computer", 1, [&] {
    archive.sync("position", position_);
    archive.sync("to_bit", to_bit_);
    archive.sync("bit", bit_);
    archive.sync("driver", driver_);
    archive.sync("request", request_);
    archive.sync("level", level_);
  });
}

} // namespace vitrine::cores::hx20
