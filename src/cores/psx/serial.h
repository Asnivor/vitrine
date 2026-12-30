// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "cores/psx/timers.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::psx {

class Ports;

// The synchronous controller port (SIO0) and asynchronous link port (SIO1).
// The board clocks the shifter in CPU cycles. A disconnected controller bus
// reads high and never asserts DSR. The link port has no cable and no CTS.
// Register layout and receive FIFO behaviour from psx-spx Serial Interfaces.
class Serial {
public:
  enum Port : unsigned { kData = 0, kStatus = 4, kMode = 8, kBaud = 12 };
  explicit Serial(bool link = false) : link_(link) {}
  void attach(Ports& ports) { ports_ = &ports; }
  unsigned read(unsigned port, unsigned width);
  void write(unsigned port, unsigned value, unsigned mask, Interrupts& interrupts);
  void advance(unsigned clocks, Interrupts& interrupts);
  unsigned quiet() const; // the clocks before which it can't interrupt
  void sync_state(emu::StateArchive& archive);

private:
  void start();
  void update(Interrupts& interrupts);
  unsigned period() const;

  const bool link_;
  Ports* ports_ = nullptr;
  unsigned ack_ = 0;
  unsigned mode_ = 0, control_ = 0, baud_ = 0, countdown_ = 0;
  std::array<std::uint8_t, 8> fifo_{};
  unsigned head_ = 0, count_ = 0;
  std::uint8_t holding_ = 0, shifting_ = 0;
  bool full_ = false, irq_ = false;
};

} // namespace vitrine::cores::psx
