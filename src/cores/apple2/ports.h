// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2e.cpp (BSD-3-Clause, copyright-holders R. Belmont and others)

#pragma once

#include "devices/io/mos6551/mos6551.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::apple2 {

// The mouse as the IIc and the Laser 128 see it: for each axis a line that changes with every step (X0, Y0), which can
// interrupt on the edge chosen, and one that gives the direction (X1, Y1). The firmware does the counting.
class Mouse {
public:
  struct Axis {
    bool step = false, direction = false;
    bool falling = false; // the edge that interrupts
    bool interrupt = false;
    std::int32_t left = 0; // steps still to make

    void sync(emu::StateArchive& ar) {
      ar.sync("Step", step);
      ar.sync("Direction", direction);
      ar.sync("Falling", falling);
      ar.sync("Interrupt", interrupt);
      ar.sync("Left", left);
    }
  };

  Axis x, y;
  bool enabled = false; // its interrupts
  bool irq = false;

  void move(int dx, int dy) {
    x.left += dx;
    y.left += dy;
  }
  // One step at most on each axis; the machine calls it once a scanline.
  void tick() {
    if (x.left != 0) {
      take_step(x, x.left > 0);
    }
    if (y.left != 0) {
      take_step(y, y.left < 0);
    }
  }
  void clear() { x.interrupt = y.interrupt = irq = false; }
  void sync_state(emu::StateArchive& ar) {
    x.sync(ar);
    y.sync(ar);
    ar.sync("Enabled", enabled);
    ar.sync("Irq", irq);
  }

private:
  void take_step(Axis& axis, bool direction) {
    axis.left += axis.left > 0 ? -1 : 1;
    axis.direction = direction;
    if (enabled && axis.step == axis.falling) {
      axis.interrupt = irq = true;
    }
    axis.step = !axis.step;
  }
};

// Apple's memory expansion card, and the later IIcs' and Laser 128s' own: a 24-bit address in three registers, and a
// fourth that reads and writes the byte there and moves on to the next.
class MemoryExpansion {
public:
  explicit MemoryExpansion(std::size_t bytes) : ram_(bytes, 0) {}

  [[nodiscard]] bool fitted() const { return !ram_.empty(); }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    address_ = 0;
  }
  [[nodiscard]] std::uint8_t peek(unsigned port) const {
    switch (port & 3) {
    case 0:
      return static_cast<std::uint8_t>(address_);
    case 1:
      return static_cast<std::uint8_t>(address_ >> 8);
    case 2:
      return static_cast<std::uint8_t>(address_ >> 16 | kUnusedBits);
    default:
      return address_ < ram_.size() ? ram_[address_] : 0xFF;
    }
  }
  std::uint8_t read(unsigned port) {
    const auto value = peek(port);
    if ((port & 3) == 3) {
      next();
    }
    return value;
  }
  void write(unsigned port, std::uint8_t value) {
    const unsigned part = port & 3;
    if (part == 3) {
      if (address_ < ram_.size()) {
        ram_[address_] = value;
      }
      next();
      return;
    }
    const unsigned shift = part * 8;
    address_ = (address_ & ~(0xFFu << shift)) | static_cast<std::uint32_t>(value) << shift;
  }
  void sync_state(emu::StateArchive& ar) {
    ar.sync_array("ExpansionRam", std::span(ram_));
    ar.sync("ExpansionAddress", address_);
  }

private:
  static constexpr std::uint32_t kUnusedBits = 0xF0; // the 20 bits of a full card leave these high

  void next() { address_ = (address_ + 1) & 0xFFFFFF; }

  std::vector<std::uint8_t> ram_;
  std::uint32_t address_ = 0;
};

// The eighth bit of what goes to a serial printer. Apple's firmware leaves it set in text, and the ImageWriter takes no
// notice of it until a program sends ESC Z, NUL, space (for graphics); ESC D, NUL, space goes back.
class SerialPrinter {
public:
  std::uint8_t receive(std::uint8_t value) {
    last_ = last_ << 8 | (value & 0x7F);
    if (last_ == kKeepBit) {
      keep_bit_ = true;
    } else if (last_ == kDropBit) {
      keep_bit_ = false;
    }
    return keep_bit_ ? value : value & 0x7F;
  }
  void sync_state(emu::StateArchive& ar) {
    ar.sync("PrinterLast", last_);
    ar.sync("PrinterKeepsBit", keep_bit_);
  }

private:
  static constexpr std::uint32_t kKeepBit = 0x1B5A0020;
  static constexpr std::uint32_t kDropBit = 0x1B440020;

  std::uint32_t last_ = 0;
  bool keep_bit_ = false;
};

// What the IIc and the Laser 128 have built in where the IIe has cards: the mouse, the vertical blanking interrupt,
// two serial ports and, on some, the memory expansion.
struct Ports {
  explicit Ports(std::size_t expansion_bytes) : expansion(expansion_bytes) {}

  Mouse mouse;
  bool mouse_button = false;
  bool vbl_enabled = false, vbl_irq = false;
  devices::Mos6551 printer_port{0x00}, modem_port{0x00};
  SerialPrinter printer;
  MemoryExpansion expansion;

  [[nodiscard]] bool irq() const { return mouse.irq || vbl_irq; }
  void reset() {
    mouse.enabled = mouse.x.falling = mouse.y.falling = false;
    mouse.clear();
    vbl_enabled = vbl_irq = false;
    printer_port.reset();
    modem_port.reset();
  }
  void sync_state(emu::StateArchive& ar) {
    mouse.sync_state(ar);
    ar.sync("MouseButton", mouse_button);
    ar.sync("VblEnabled", vbl_enabled);
    ar.sync("VblIrq", vbl_irq);
    printer_port.sync_state(ar);
    modem_port.sync_state(ar);
    printer.sync_state(ar);
    expansion.sync_state(ar);
  }
};

} // namespace vitrine::cores::apple2
