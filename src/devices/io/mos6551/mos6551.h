// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar src/mos6551.c (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::devices {

// MOS Technology's 6551 ACIA (README.md), as the Dragon 64 has it on its serial port, with nothing plugged in:
// the four registers (receive/transmit data, status, command, control), the status's "transmit register empty"
// always set (the Dragon 64's ROM checks for it), a programmed reset (a write to the status register), reading
// the status clearing its IRQ bit. Bytes written to the transmit register are kept for the owner (`sent`, a serial
// printer's), up to a limit; nothing is ever received.
class Mos6551 {
public:
  // `reset_command` is what a programmed reset leaves in the command register's low five bits: 02 in Rockwell's
  // part, which switches its receiver's interrupt off, and 00 in Synertek's.
  Mos6551() : Mos6551(0x02) {}
  explicit Mos6551(std::uint8_t reset_command) : reset_command_(reset_command) {
    sent.reserve(kSentRoom);  // (room set aside: run_frame allocates nothing)
    reset();
  }
  void reset() {
    status_ = 0x10;
    command_ = 0;
    control_ = 0;
  }
  std::uint8_t read(int reg) {
    switch (reg & 3) {
    case 0: return 0;  // receive data
    case 1: {
      const std::uint8_t s = status_;
      status_ = static_cast<std::uint8_t>(status_ & ~0x80);
      return s;
    }
    case 2: return command_;
    default: return control_;
    }
  }
  [[nodiscard]] std::uint8_t peek(int reg) const {
    switch (reg & 3) {
    case 0: return 0;
    case 1: return status_;
    case 2: return command_;
    default: return control_;
    }
  }
  void write(int reg, std::uint8_t v) {
    switch (reg & 3) {
    case 0:
      if (sent.size() < kSentRoom) sent.push_back(v);
      break;
    case 1:  // programmed reset
      command_ = static_cast<std::uint8_t>((command_ & ~0x1F) | reset_command_);
      break;
    case 2: command_ = v; break;
    default: control_ = v; break;
    }
  }

  // What was transmitted since the owner last cleared it (output only: not state).
  std::vector<std::uint8_t> sent;
  static constexpr std::size_t kSentRoom = 4096;

  void sync_state(emu::StateArchive& ar) {
    ar.section("Mos6551", 1, [&] {
      ar.sync("status", status_);
      ar.sync("command", command_);
      ar.sync("control", control_);
    });
  }

private:
  std::uint8_t reset_command_;
  std::uint8_t status_ = 0x10, command_ = 0, control_ = 0;
};

} // namespace vitrine::devices
