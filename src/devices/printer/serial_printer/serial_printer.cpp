// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/printer/serial_printer/serial_printer.h"

namespace vitrine::devices {

SerialPrinter::SerialPrinter(std::uint32_t clock_hz, std::uint32_t baud) : clock_hz_(clock_hz), baud_(baud) {
  printed_.reserve(kPrintedRoom);
}

void SerialPrinter::power_on() {
  mark_ = true;
  receiving_ = false;
  start_ = 0;
  bit_ = 0;
  shift_ = 0;
}

std::int64_t SerialPrinter::sample_time(int n) const {
  // the middle of bit n (the start bit is bit 0): (2n + 1) / 2 bit times after the start edge
  return start_ + (static_cast<std::int64_t>(2 * n + 1) * clock_hz_) / (2 * static_cast<std::int64_t>(baud_));
}

void SerialPrinter::advance(std::int64_t time) {
  // the line has held `mark_` since the last change, so every sample before `time` reads it
  while (receiving_ && sample_time(bit_) < time) {
    if (bit_ == 0) { // the middle of the start bit: a line that is back by then only had a spike
      receiving_ = !mark_;
      ++bit_;
      continue;
    }
    if (bit_ < 9) {
      shift_ = static_cast<std::uint8_t>(shift_ >> 1 | (mark_ ? 0x80 : 0));
      ++bit_;
      continue;
    }
    if (mark_ && printed_.size() < kPrintedRoom) {
      printed_.push_back(shift_);  // (a space for the stop bit: a framing error, dropped)
    }
    receiving_ = false;
  }
}

void SerialPrinter::line(std::int64_t time, bool mark) {
  advance(time);
  if (mark == mark_) {
    return;
  }
  mark_ = mark;
  if (!mark && !receiving_) {
    receiving_ = true;  // a start bit
    start_ = time;
    bit_ = 0;
    shift_ = 0;
  }
}

void SerialPrinter::sync_state(emu::StateArchive& ar) {
  ar.section("SerialPrinter", 2, [&] {
    ar.sync("mark", mark_);
    ar.sync("receiving", receiving_);
    ar.sync("start", start_);
    ar.sync("bit", bit_);
    if (ar.is_reading() && ar.section_version() < 2) {
      ++bit_; // the start bit wasn't counted
    }
    ar.sync("shift", shift_);
  });
}

} // namespace vitrine::devices
