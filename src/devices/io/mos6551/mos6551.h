// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/mos6551.c (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later)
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
// printer's), up to a limit. Nothing is received unless the owner calls receive(), for a machine with something on
// the line (the Corvus Concept's keyboard): the character is then in the receive register, with the status's "receive
// register full" and, if the command register allows it, the interrupt.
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
  // The modem lines, true for high, which means that nothing answers.
  void set_dcd(bool level) {
    dcd_ = level;
    status_ = static_cast<std::uint8_t>(level ? (status_ | 0x20) : (status_ & ~0x20));
  }
  void set_dsr(bool level) {
    dsr_ = level;
    status_ = static_cast<std::uint8_t>(level ? (status_ | 0x40) : (status_ & ~0x40));
  }
  void set_cts(bool level) { cts_ = level; }
  [[nodiscard]] bool dcd() const { return dcd_; }
  [[nodiscard]] bool dsr() const { return dsr_; }
  [[nodiscard]] bool cts() const { return cts_; }
  std::uint8_t read(int reg) {
    switch (reg & 3) {
    case 0:  // receive data
      status_ = static_cast<std::uint8_t>(status_ & ~(kReceiveFull | kOverrun));
      return received_;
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
    case 0: return received_;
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

  // A character from the line. One that arrives before the last was read is lost, and the status says so. Nothing
  // comes in while DTR is off (the command register's bit 0), which is the chip's way to switch its receiver off.
  void receive(std::uint8_t value) {
    if ((command_ & kDataTerminalReady) == 0) {
      return;
    }
    if ((status_ & kReceiveFull) != 0) {
      status_ |= kOverrun;
      return;
    }
    received_ = value;
    status_ |= kReceiveFull;
    if ((command_ & kReceiveInterruptOff) == 0) {
      status_ |= kInterrupt;
    }
  }
  [[nodiscard]] bool receive_full() const { return (status_ & kReceiveFull) != 0; }
  // The IRQ pin: only a received character asks, and reading the status answers it.
  [[nodiscard]] bool irq() const { return (status_ & kInterrupt) != 0; }

  // What was transmitted since the owner last cleared it (output only: not state).
  std::vector<std::uint8_t> sent;
  static constexpr std::size_t kSentRoom = 4096;

  void sync_state(emu::StateArchive& ar) {
    ar.section("Mos6551", 3, [&] {
      ar.sync("status", status_);
      ar.sync("command", command_);
      ar.sync("control", control_);
      if (!ar.is_reading() || ar.section_version() >= 2) {
        ar.sync("received", received_);
      } else {
        received_ = 0;
      }
      if (ar.section_version() >= 3) {
        ar.sync("dcd", dcd_);
        ar.sync("dsr", dsr_);
        ar.sync("cts", cts_);
      } else {
        dcd_ = false;
        dsr_ = false;
        cts_ = false;
      }
    });
  }

private:
  // Status register bits.
  static constexpr std::uint8_t kOverrun = 0x04;
  static constexpr std::uint8_t kReceiveFull = 0x08;
  static constexpr std::uint8_t kInterrupt = 0x80;
  // Command register bits.
  static constexpr std::uint8_t kDataTerminalReady = 0x01;
  static constexpr std::uint8_t kReceiveInterruptOff = 0x02;

  std::uint8_t reset_command_;
  std::uint8_t status_ = 0x10, command_ = 0, control_ = 0;
  std::uint8_t received_ = 0;
  bool dcd_ = false, dsr_ = false, cts_ = false;
};

} // namespace vitrine::devices
