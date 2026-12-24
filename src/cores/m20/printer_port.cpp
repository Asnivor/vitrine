// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m20/printer_port.h"

namespace vitrine::cores::m20 {
namespace {

// Port B with nothing connected: every line is high but the printer's "on line".
constexpr std::uint8_t kNoPrinter = 0xEF;
// On line, not busy (bit 1), with paper (bit 3), asking for data (bit 2) and without a fault (bit 5).
constexpr std::uint8_t kPrinterReady = 0xF5;

// Port C.
constexpr std::uint8_t kStrobe = 0x20;
constexpr std::uint8_t kInterruptEnable = 0x40;
constexpr std::uint8_t kBufferEmpty = 0x80;
constexpr std::uint8_t kRequest = 0x08;
constexpr std::uint8_t kPlainLines = 0x37;

} // namespace

void PrinterPort::reset() {
  data_ = 0;
  lines_ = 0;
  full_ = false;
  interrupts_ = false;
}

std::uint8_t PrinterPort::read(int reg) const {
  switch (reg) {
  case 0: return data_;
  case 1: return connected_ ? kPrinterReady : kNoPrinter;
  case 2:
    return static_cast<std::uint8_t>((lines_ & kPlainLines) | (interrupt() ? kRequest : 0) |
                                     (interrupts_ ? kInterruptEnable : 0) | (full_ ? 0 : kBufferEmpty));
  default: return 0xFF;
  }
}

std::optional<std::uint8_t> PrinterPort::write(int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    data_ = value;
    full_ = true;
    return std::nullopt;
  case 2: return set_lines(value);
  case 3: {
    if ((value & 0x80) != 0) { // the ports' modes, which clears them
      reset();
      return std::nullopt;
    }
    const auto bit = static_cast<std::uint8_t>(1U << (value >> 1 & 7));
    const bool on = (value & 1) != 0;
    if (bit == kInterruptEnable) {
      interrupts_ = on;
      return std::nullopt;
    }
    return set_lines(static_cast<std::uint8_t>(on ? lines_ | bit : lines_ & ~bit));
  }
  default: return std::nullopt;
  }
}

std::optional<std::uint8_t> PrinterPort::set_lines(std::uint8_t value) {
  const bool strobed = ((lines_ ^ value) & kStrobe) != 0;
  lines_ = value;
  if (!strobed || !full_ || !connected_) {
    return std::nullopt;
  }
  full_ = false; // the printer's acknowledgement
  return data_;
}

void PrinterPort::sync_state(emu::StateArchive& archive) {
  archive.section("printer_port", 1, [&] {
    archive.sync("data", data_);
    archive.sync("lines", lines_);
    archive.sync("full", full_);
    archive.sync("interrupts", interrupts_);
  });
}

} // namespace vitrine::cores::m20
