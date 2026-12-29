// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/visual/v1050.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::v1050 {

// One of the two 8255s that the processors talk through, both of them in mode 1: port B of each is wired to port A of
// the other, and two lines of port C are the strobe and the acknowledgement, which the programs work by hand.
class Handshake {
public:
  // Which of port C's lines strobes the other side, and which acknowledges what came from there. Both are active low.
  Handshake(std::uint8_t strobe, std::uint8_t acknowledge) : strobe_(strobe), acknowledge_(acknowledge) {}

  void connect(Handshake& other) { other_ = &other; }

  void reset() {
    in_ = out_ = lines_ = 0;
    set_ = arrived_ = waiting_ = arrival_enabled_ = departure_enabled_ = false;
  }

  std::uint8_t read(int reg) {
    switch (reg & 3) {
    case 0:
      arrived_ = false;
      return in_;
    case 1:
      return out_;
    case 2:
      return status();
    default:
      return 0xFF;
    }
  }
  void write(int reg, std::uint8_t value) {
    switch (reg & 3) {
    case 1:
      out_ = value;
      waiting_ = true;
      break;
    case 3:
      control(value);
      break;
    default:
      break;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("in", in_);
    archive.sync("out", out_);
    archive.sync("lines", lines_);
    archive.sync("set", set_);
    archive.sync("arrived", arrived_);
    archive.sync("waiting", waiting_);
    archive.sync("arrival_enabled", arrival_enabled_);
    archive.sync("departure_enabled", departure_enabled_);
  }

private:
  [[nodiscard]] std::uint8_t status() const {
    int value = lines_;
    value |= !waiting_ && departure_enabled_ ? 0x01 : 0;
    value |= !waiting_ ? 0x02 : 0;
    value |= departure_enabled_ ? 0x04 : 0;
    value |= arrived_ && arrival_enabled_ ? 0x08 : 0;
    value |= arrival_enabled_ ? 0x10 : 0;
    value |= arrived_ ? 0x20 : 0;
    return static_cast<std::uint8_t>(value);
  }
  void control(std::uint8_t value) {
    if ((value & 0x80) != 0) {
      reset();
      set_ = true;
      return;
    }
    const bool on = (value & 1) != 0;
    switch (value >> 1 & 7) {
    case 2:
      departure_enabled_ = on;
      break;
    case 4:
      arrival_enabled_ = on;
      break;
    case 6:
      set_line(0x40, on);
      break;
    case 7:
      set_line(0x80, on);
      break;
    default:
      break;
    }
  }
  void set_line(std::uint8_t line, bool on) {
    const bool fell = (lines_ & line) != 0 && !on;
    lines_ = static_cast<std::uint8_t>(on ? lines_ | line : lines_ & ~line);
    if (!fell || !other_->set_) {
      return;
    }
    if (line == strobe_) {
      other_->in_ = out_;
      other_->arrived_ = true;
    } else if (line == acknowledge_) {
      other_->waiting_ = false;
    }
  }

  std::uint8_t strobe_;
  std::uint8_t acknowledge_;
  Handshake* other_ = nullptr;
  std::uint8_t in_ = 0;
  std::uint8_t out_ = 0;
  std::uint8_t lines_ = 0;
  bool set_ = false;     // the program has set the chip up
  bool arrived_ = false; // a byte is in port A
  bool waiting_ = false; // the one in port B hasn't been taken
  bool arrival_enabled_ = false;
  bool departure_enabled_ = false;
};

} // namespace vitrine::cores::v1050
